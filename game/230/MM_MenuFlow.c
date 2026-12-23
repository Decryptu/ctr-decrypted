#include <common.h>
#include <platform/native_dev.h>
#include <ctr_menu_strings.h>
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
#include "../../ap/ap_adventure_entry.h"
#endif

// In-game options menu (see game/230/MM_ConfigMenu.c): the config-enabled main
// menu row arrays (adding the OPTIONS row) and the options RectMenu.
extern struct MenuRow s_rowsMainMenuBasicConfig[];
extern struct MenuRow s_rowsMainMenuWithSBConfig[];
extern struct RectMenu g_configMenu;
void MM_MainRows_Link(struct MenuRow *rows);
void MM_Config_DevOpenPage(const char *page); // MM_ConfigMenu.c
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
void MM_Solo_OpenFromTitle(void); // MM_ConfigMenu.c (#89)
int MM_Setup_ShouldOpen(void);    // MM_Setup.c, first-launch setup
void MM_Setup_OpenFromTitle(void);
#endif
#ifdef CTR_CUSTOM_PACKAGES
void MM_Mods_OpenFromTitle(void); // MM_ConfigMenu.c
void MM_Mods_DevOpen(int tab);     // MM_CustomManager.c
#endif

#ifdef CTR_NATIVE
#include <ctr_speed_class.h>

// The SPEED screen (docs/SPEED-CLASS.md): Classic or 200cc, built like the
// DIFFICULTY screen. It follows DIFFICULTY in Arcade, the player count in VS
// and the Time Trial row, then leaves for the character select as those did.
static void MM_MenuProc_SpeedClass(struct RectMenu *menu);

static struct MenuRow s_rowsSpeedClass[] = {
	{CTR_LNG_CLASSIC, 0, 1, 0, 0},
	{CTR_LNG_200CC, 0, 1, 1, 1},
	{RECTMENU_STRING_NONE},
};

static struct RectMenu s_menuSpeedClass = {
	.stringIndexTitle = CTR_LNG_SPEED,
	.state = CENTER_ON_X,
	.rows = s_rowsSpeedClass,
	.funcPtr = MM_MenuProc_SpeedClass,
};

// Open the SPEED screen under menu, with the cursor on the last pick.
static void MM_SpeedClass_Open(struct RectMenu *menu)
{
	// Overlay 230's menus are restored when the menu level loads, but this one
	// lives outside them and would keep the state of its last pick: drawn as a
	// finished choice, it takes no input and the screen locks.
	s_menuSpeedClass.state = CENTER_ON_X;
	s_menuSpeedClass.rowSelected = (g_config.speedClass == SPEED_CLASS_200CC) ? 1 : 0;
	menu->ptrNextBox_InHierarchy = &s_menuSpeedClass;
	menu->state |= ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY;
}

static void MM_MenuProc_SpeedClass(struct RectMenu *menu)
{
	s16 row = menu->rowSelected;

	// back to the menu that opened it
	if (row == -1)
	{
		menu->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
		return;
	}
	if (row < 0 || row >= SPEED_CLASS_COUNT)
	{
		return;
	}

	g_config.speedClass = row;
	NativeConfig_Save();

	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
	MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;
	menu->state |= ONLY_DRAW_TITLE;
}

// Time Trial submenu: Classic, 200cc, or Ghost Replay (replays saved Classic
// Time Trial ghosts with playback controls and the live input viewer).
static void MM_MenuProc_TimeTrial(struct RectMenu *menu);

static struct MenuRow s_rowsTimeTrial[] = {
	{CTR_LNG_CLASSIC, 0, 1, 0, 0},
	{CTR_LNG_200CC, 0, 2, 1, 1},
	{CTR_LNG_GHOST_REPLAY, 1, 2, 2, 2},
	{RECTMENU_STRING_NONE},
};

static struct RectMenu s_menuTimeTrial = {
	.stringIndexTitle = RECTMENU_STRING_NONE,
	.state = CENTER_ON_X,
	.rows = s_rowsTimeTrial,
	.funcPtr = MM_MenuProc_TimeTrial,
};

static void MM_TimeTrial_Open(struct RectMenu *menu)
{
	s_menuTimeTrial.state = CENTER_ON_X;
	s_menuTimeTrial.rowSelected = (g_config.speedClass == SPEED_CLASS_200CC) ? 1 : 0;
	menu->ptrNextBox_InHierarchy = &s_menuTimeTrial;
	menu->state |= ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY;
}

static void MM_MenuProc_TimeTrial(struct RectMenu *menu)
{
	s16 row = menu->rowSelected;

	if (row == -1)
	{
		menu->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
		return;
	}
	if (row == 2)
	{
		gNativeGhostReplayMode = 1;
		NativeGhostInput_ClearSelection();
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_GHOST_REPLAY;
		menu->state |= ONLY_DRAW_TITLE;
		return;
	}
	if (row < 0 || row >= SPEED_CLASS_COUNT)
	{
		return;
	}

	g_config.speedClass = row;
	NativeConfig_Save();

	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
	MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;
	menu->state |= ONLY_DRAW_TITLE;
}
#endif

s32 MM_TransitionInOut(struct TransitionMeta *meta, s32 framesPassed, s32 numFrames)
{
	s16 negativeTransitionState;
	s16 allTransitionsDone;
	u16 transitionIndex;
	s32 transitionFrame;
	s16 start;
	s16 framesLeft;

	allTransitionsDone = 1;
	negativeTransitionState = 0;
	transitionIndex = 0;
	start = meta->headStart;
	transitionFrame = framesPassed;

	// last member of array is null-terminated with 0xFFFF
	for (/**/; start > -1; meta++, transitionIndex++, start = meta->headStart)
	{
		framesLeft = (s16)transitionFrame - start;

		if ((framesLeft == MM_TRANSITION_SWISH_FRAME) && (transitionIndex == 0))
		{
			// Play "swoosh" sound for menu transition
			OtherFX_Play(MM_TRANSITION_SWISH_SFX, 0);
		}

		if (framesLeft < 1)
		{
			allTransitionsDone = 0;
			meta->currX = 0;
			meta->currY = 0;
		}
		else if (framesLeft >= (s16)numFrames)
		{
			negativeTransitionState = 0;
			meta->currX = meta->distX;
			meta->currY = meta->distY;
		}
		else
		{
			allTransitionsDone = 0;
			negativeTransitionState = allTransitionsDone;
			meta->currX = framesLeft * meta->distX / (s16)numFrames;
			meta->currY = framesLeft * meta->distY / (s16)numFrames;
		}
	}
	return allTransitionsDone ? 1 : (negativeTransitionState ? -1 : 0);
}

void MM_MenuProc_Main(struct RectMenu *menu)
{
	register CtrPsxReg timeTrialSetupTracker CTR_PSX_REGISTER("$3");
	register struct RectMenu *mainMenu CTR_PSX_REGISTER("$16");
	struct Title *titleObj;
	s16 choose;

	mainMenu = menu;

	// if scrapbook is unlocked, change "rows" to extended array. Both variants add
	// the OPTIONS row that routes into the in-game config menu (see MM_ConfigMenu.c).
	if ((MM_GAME_UNLOCKS[MEMCARD_BIT_WORD(GAME_UNLOCK_BIT_SCRAPBOOK)] & MEMCARD_BIT_MASK(GAME_UNLOCK_BIT_SCRAPBOOK)) != 0)
	{
		MM_MENU_MAIN.rows = s_rowsMainMenuWithSBConfig;
	}
	else
	{
		MM_MENU_MAIN.rows = s_rowsMainMenuBasicConfig;
	}
	MM_MainRows_Link(MM_MENU_MAIN.rows);

	MM_ParseCheatCodes();
	MM_ToggleRows_Difficulty();
	MM_ToggleRows_PlayerCount();

	// If you are at the highest hierarchy level of main menu
	if (mainMenu->funcState == RECTMENU_FUNC_STATE_UPDATE)
	{
		MM_Title_MenuUpdate();

		if (
		    // main menu, "title" exists, and timer >= 230
		    (MM_TITLE_MENU_STATE == TITLE_MENU_STATE_IN_MENU) && (MM_TITLE_OBJECT != NULL) && (TITLE_INTRO_TM_DRAW_MIN_FRAME < (s16)MM_TITLE_INTRO_FRAME))
		{
			DecalFont_DrawLineOT(GAME_LANGUAGE_STRINGS[LNG_TM], MM_TITLE_TM_X, MM_TITLE_TM_Y, FONT_SMALL, ORANGE,
			                     &GAME_TRACKER->backBuffer->otMem.uiOT[MM_TITLE_TM_OT_INDEX]);
#ifdef CTR_AP
			// Pair-version update notice (issue #150) -- one line, no version
			// numbers, under the same two gates and in the same OT slot as the
			// trademark line above: these are exactly the frames where the title has
			// settled and text here is readable. Self-gates on the connected seed, so
			// a session with no slot_data -- and the whole vanilla build -- draws
			// nothing.
			AP_DrawTitleUpdateNotice(&GAME_TRACKER->backBuffer->otMem.uiOT[MM_TITLE_TM_OT_INDEX]);
			// "DECRYPTED" under the banner, only while no submenu is open.
			if ((MM_MENU_MAIN.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0)
				AP_DrawTitleNameLine(&GAME_TRACKER->backBuffer->otMem.uiOT[MM_TITLE_TM_OT_INDEX]);
			// One-click connect (issue #334): these same settled frames, with no
			// submenu open, are where a waiting room link may be offered.
			if ((MM_MENU_MAIN.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0)
				AP_LinkMainMenuSettled(mainMenu);
			// Signed updater (issue #301): the offer, download and restart
			// prompts appear only on these settled frames, never in a race.
			if ((D230.menuMainMenu.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0)
				AP_UpdateMainMenuSettled(mainMenu);
			// A room with missing tracks offers to download them, on the same frames.
			if ((D230.menuMainMenu.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0)
				AP_SeedPromptMainMenuSettled(mainMenu);
#if !defined(CTR_AP_AUTHORING)
			// First launch: the guided setup, once the title has settled.
			if ((D230.menuMainMenu.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0 && MM_Setup_ShouldOpen())
			{
				MM_Setup_OpenFromTitle();
				sdata->ptrDesiredMenu = &g_configMenu;
			}
#endif
			AP_LinkDrawTitleHint(&GAME_TRACKER->backBuffer->otMem.uiOT[MM_TITLE_TM_OT_INDEX]);
#endif
		}

		if ((MM_MENU_MAIN.state & DRAW_NEXT_MENU_IN_HIERARCHY) == 0)
		{
			GAME_TRACKER->numPlyrNextGame = 1;
			// CTR_DEV_OPTIONS=<page>: open OPTIONS on that page, once.
			const char *devOptionsPage = NativeDev_OptionsPage();
			if (devOptionsPage != NULL)
			{
				MM_Config_DevOpenPage(devOptionsPage);
				sdata->ptrDesiredMenu = &g_configMenu;
			}
#ifdef CTR_CUSTOM_PACKAGES
			// CTR_DEV_MODS=<tab>: open the Mods screen on that tab, once.
			const int devModsTab = NativeDev_ModsTab();
			if (devModsTab > 0)
			{
				MM_Mods_DevOpen(devModsTab);
				sdata->ptrDesiredMenu = &g_configMenu;
			}
#endif
			// This runs every frame until the level loads, after the title has
			// set up a CTR_DEV_RACE, so a VS race's player count goes here.
			if (NativeDev_RaceTrack() >= 0)
			{
				GAME_TRACKER->numPlyrNextGame = (u8)NativeDev_RacePlayers();
			}

			// CTR_DEV_CHARACTER_SELECT: leave the title for the Arcade (or Time
			// Trial) character select, the way Time Trial does. The player count is
			// set on every frame of the fade-out, like the one above.
			if (NativeDev_CharacterSelect())
			{
				GAME_TRACKER->numPlyrNextGame = (u8)NativeDev_RacePlayers();
				if (MM_TITLE_MENU_STATE != TITLE_MENU_STATE_EXITING)
				{
					GAME_TRACKER->gameMode1 |= (NativeDev_CharacterSelect() == 2) ? TIME_TRIAL : ARCADE_MODE;
					MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;
					MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
				}
			}

			// if button pressed, reset timer
			if (GAMEPADS->anyoneHeldCurr != 0)
			{
				GAME_TRACKER->demoCountdownTimer = FPS_DOUBLE(TITLE_DEMO_IDLE_FRAMES);
			}

			// if no buttons pressed, check demo mode
			else
			{
				GAME_TRACKER->demoCountdownTimer--;
				// The dev switches skip the title's idle wait. The title menu still
				// ticks while the chosen level loads, by which time the same timer
				// counts the demo race, so leave it alone once a demo has started.
				if (((NativeDev_DemoTrack() >= 0) || (NativeDev_RaceTrack() >= 0)) && (GAME_TRACKER->boolDemoMode == 0))
					GAME_TRACKER->demoCountdownTimer = 0;

				// If time runs out
				if (GAME_TRACKER->demoCountdownTimer < 1)
				{
					// Transition out of main menu
					MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

					// Go to a cutscene of some kind, either the Oxide intro
					// or a demo-mode race.
					MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_DEMO;
				}
			}
		}
	}

	MM_Title_Init();

	// if drawing ptrNextBox_InHierarchy
	if ((mainMenu->state & DRAW_NEXT_MENU_IN_HIERARCHY) != 0)
	{
		MM_TITLE_INTRO_FRAME = TITLE_INTRO_SKIP_FRAME;
	}

	// if funcPtr is null
	if ((mainMenu->state & EXECUTE_FUNCPTR) == 0)
	{
		return;
	}

	titleObj = MM_TITLE_OBJECT;

	// if "title" object exists
	if (titleObj != NULL)
	{
		// CameraPosOffset X
		titleObj->cameraPosOffset.x = 0;
	}

	// if you are at highest level of menu hierarchy
	if (mainMenu->funcState != RECTMENU_FUNC_STATE_INPUT)
	{
		// leave the function
		return;
	}

	// If you are here, then you must not be
	// at the highest level of menu hierarchy

	// if row is negative, do nothing
	if (mainMenu->rowSelected < 0)
	{
		return;
	}
	// clear flags from game mode
	GAME_TRACKER->gameMode1 &= ~(BATTLE_MODE | ADVENTURE_MODE | TIME_TRIAL | ADVENTURE_ARENA | ARCADE_MODE | ADVENTURE_CUP);

	// clear more game mode flags
	GAME_TRACKER->gameMode2 &= ~(CUP_ANY_KIND);

	mainMenu->state |= ONLY_DRAW_TITLE;

	// Default to 3,
	// this intentionally disables the 1-lap cheat
	// in Time Trial and Adventure, DONT change it
	GAME_TRACKER->numLaps = MM_DEFAULT_LAP_COUNT;

	// get LNG index of row selected
	choose = mainMenu->rows[mainMenu->rowSelected].stringIndex;

#if defined(CTR_NATIVE)
	gNativeGhostReplayMode = 0;
	gNativeGhostChallengeClassic = 0;
	NativeGhostInput_ClearSelection();
#endif

	switch (choose)
	{
	// Adventure Mode
	case LNG_ADVENTURE:
	{
		struct GameTracker *adventureTracker;

		adventureTracker = GAME_TRACKER;

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
		// Same state Play Solo and room links apply when they open the save
		// rows. Continue or start over is asked after choosing the save.
		AP_AdventureEntry_Apply(adventureTracker);
		mainMenu->state &= ~ONLY_DRAW_TITLE;
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_ADV_LOAD;
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
#else
		// Turn on Adventure Mode
		adventureTracker->gameMode1 |= ADVENTURE_MODE;

		// menu for new/load
		mainMenu->ptrNextBox_InHierarchy = &MM_MENU_ADVENTURE;
		mainMenu->state |= DRAW_NEXT_MENU_IN_HIERARCHY;
#endif

		// Turn off item cheats
		adventureTracker->gameMode2 &= ~CHEAT_WUMPA;
		adventureTracker->gameMode2 &= ~CHEAT_TURBO;
		adventureTracker->gameMode2 &= ~CHEAT_MASK;
		adventureTracker->gameMode2 &= ~CHEAT_ENGINE;
		adventureTracker->gameMode2 &= ~CHEAT_BOMBS;
		return;
	}

	// Time Trial
	case LNG_TIME_TRIAL:
		timeTrialSetupTracker = (CtrPsxReg)GAME_TRACKER;
		{
#ifndef CTR_NATIVE
			// Leave main menu hierarchy
			MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

			// Leave through the normal character-select flow.
			MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;
#endif

			// set game mode to Time Trial Mode
			((struct GameTracker *)timeTrialSetupTracker)->numPlyrNextGame = 1;
			((struct GameTracker *)timeTrialSetupTracker)->gameMode1 |= TIME_TRIAL;
			GAME_TRACKER->gameMode2 &= ~CHEAT_WUMPA;
			GAME_TRACKER->gameMode2 &= ~CHEAT_TURBO;
			GAME_TRACKER->gameMode2 &= ~CHEAT_MASK;
			GAME_TRACKER->gameMode2 &= ~CHEAT_ENGINE;
			GAME_TRACKER->gameMode2 &= ~CHEAT_BOMBS;

#ifdef CTR_NATIVE
			// Time Trial picks Classic, 200cc, or Ghost Replay.
			MM_TimeTrial_Open(mainMenu);
#endif
			return;
		}

	// Arcade Mode
	case LNG_ARCADE:
	{
		// DONT change, should only work in Arcade, and VS
		if ((GAME_TRACKER->gameMode2 & CHEAT_ONELAP) != 0)
		{
			GAME_TRACKER->numLaps = MM_ONE_LAP_CHEAT_COUNT;
		}

		// set game mode to Arcade Mode
		GAME_TRACKER->gameMode1 |= ARCADE_MODE;

		// set next menu
		mainMenu->ptrNextBox_InHierarchy = &MM_MENU_RACE_TYPE;
		mainMenu->state |= DRAW_NEXT_MENU_IN_HIERARCHY;
		return;
	}

	// Versus
	case LNG_VS:
	{
		// DONT change, should only work in Arcade, and VS
		if ((GAME_TRACKER->gameMode2 & CHEAT_ONELAP) != 0)
		{
			GAME_TRACKER->numLaps = MM_ONE_LAP_CHEAT_COUNT;
		}

		// next menu is choosing single+cup
		mainMenu->ptrNextBox_InHierarchy = &MM_MENU_RACE_TYPE;
		mainMenu->state |= DRAW_NEXT_MENU_IN_HIERARCHY;
		return;
	}

	// Battle
	case LNG_BATTLE:
	{
		MM_CHARACTER_SELECT_TRANSITION_STATE = EXITING_MENU;

		// set game mode to Battle Mode
		GAME_TRACKER->gameMode1 |= BATTLE_MODE;

		// set next menu to 2P,3P,4P
		mainMenu->ptrNextBox_InHierarchy = &MM_MENU_PLAYERS_2P3P4P;
		mainMenu->state |= DRAW_NEXT_MENU_IN_HIERARCHY;
		return;
	}
		CTR_PSX_CLOBBER("$7");

	// High Score
	case LNG_HIGH_SCORE:
		// Leave main menu hierarchy
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

		// Set next stage to high score menu
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_HIGH_SCORE;
		return;

	// Scrapbook
	case LNG_SCRAPBOOK:
		// Leave main menu hierarchy
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

		// Set next stage to Scrapbook
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_SCRAPBOOK;
		return;

	// Config / Options (string 0x0E == LNG_OPTIONS). Hand off to the standalone
	// options RectMenu; it returns to the main menu on exit.
	case 0x0E:
		MM_ConfigOpen(&MM_MENU_MAIN);
		return;

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	// PLAY SOLO (#89, decision 30): the Play Solo pages of Options >
	// Connection, opened directly. Leaving Play Solo returns here.
	case AP_LNG_PLAY_SOLO:
		MM_Solo_OpenFromTitle();
		return;
#endif

#ifdef CTR_CUSTOM_PACKAGES
	// MODS: the Mods screen of Options, opened directly. Leaving it returns here.
	case CTR_LNG_MODS:
		MM_Mods_OpenFromTitle();
		sdata->ptrDesiredMenu = &g_configMenu;
		return;
#endif

	// Quit (#211): controller-first exit, mirroring the window-close path
	// (platform/native_platform.c's SDL_EVENT_WINDOW_CLOSE_REQUESTED handler).
	// Row is shared game code, present in both builds; only the AP disconnect
	// ahead of it is CTR_AP-only.
	case LNG_QUIT:
#ifdef CTR_AP
		AP_Solo_Shutdown(); // #89: let a solo server save and exit first
		AP_Net_Shutdown();
#if defined(CTR_CUSTOM_TRACKS) && defined(CTR_CUSTOM_PACKAGES)
		AP_ContentShutdownPreflight();
#endif
#endif
		Platform_Shutdown();
		exit(0);

	default:
		return;
	}
}

void MM_ToggleRows_PlayerCount(void)
{
	struct MenuRow *row;
	s16 rowIndex;

	for (rowIndex = 0; rowIndex < MM_PLAYER_1P2P_SELECTABLE_ROWS; rowIndex++)
	{
		row = &MM_ROWS_PLAYERS_1P2P[rowIndex];

		// unlock row
		row->stringIndex &= MENU_ROW_LNG_MASK;

		if ((s16)MainFrame_HaveAllPads(rowIndex + 1) == 0)
		{
			// lock row
			row->stringIndex |= MENU_ROW_LOCKED;
		}
	}

	for (rowIndex = 0; rowIndex < MM_PLAYER_2P3P4P_SELECTABLE_ROWS; rowIndex++)
	{
		row = &MM_ROWS_PLAYERS_2P3P4P[rowIndex];

		// unlock row
		row->stringIndex &= MENU_ROW_LNG_MASK;

		if ((s16)MainFrame_HaveAllPads(rowIndex + 2) == 0)
		{
			// lock row
			row->stringIndex |= MENU_ROW_LOCKED;
		}
	}
}

void MM_MenuProc_1p2p(struct RectMenu *menu)
{
	struct RectMenu *previousMenuOwner;
	s16 row;

	previousMenuOwner = menu;
	row = menu->rowSelected;

	// if uninitialized
	if (row == -1)
	{
		goto UNINITIALIZED;
	}

	if (row < -1)
	{
		return;
	}

	// if on row 0 or 1
	if (row >= MM_PLAYER_1P2P_SELECTABLE_ROWS)
	{
		return;
	}

	// row 0 is 1P, row 1 is 2P
	GAME_TRACKER->numPlyrNextGame = menu->rowSelected + 1;

	// go to difficulty box
	menu->ptrNextBox_InHierarchy = &MM_MENU_DIFFICULTY;

	menu->state |= ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY;
	return;

UNINITIALIZED:
	previousMenuOwner->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);

	GAME_TRACKER->numPlyrNextGame = 1;

	MM_CHARACTER_SELECT_TRANSITION_STATE = ENTERING_MENU;
	return;
}

void MM_MenuProc_2p3p4p(struct RectMenu *menu)
{
	register struct RectMenu *menuOwner CTR_PSX_REGISTER("$4") = menu;
	struct RectMenu *selectedMenu;
	s16 row;

	selectedMenu = menu;
	row = selectedMenu->rowSelected;

	// if uninitialized
	if (row == -1)
	{
		goto UNINITIALIZED;
	}

	if (row < -1)
	{
		return;
	}

	// row is 0, 1, 2
	if (row >= MM_PLAYER_2P3P4P_SELECTABLE_ROWS)
	{
		return;
	}

	// row 0 is 2P, row 1 is 3P, row 2 is 4P
	GAME_TRACKER->numPlyrNextGame = selectedMenu->rowSelected + 2;

#ifdef CTR_NATIVE
	// VS races pick a speed class next; Battle shares this menu and goes on.
	if ((GAME_TRACKER->gameMode1 & BATTLE_MODE) == 0)
	{
		MM_SpeedClass_Open(selectedMenu);
		return;
	}
#endif

	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
	MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;

	selectedMenu->state |= ONLY_DRAW_TITLE;
	return;

UNINITIALIZED:
	menuOwner->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);

	GAME_TRACKER->numPlyrNextGame = 1;

	MM_CHARACTER_SELECT_TRANSITION_STATE = ENTERING_MENU;
	return;
}

void MM_ToggleRows_Difficulty(void)
{
	struct RectMenu *difficultyMenu;
	s16 *firstUnlockBits;
	struct GameProgress *progress;
	struct GameTracker *gGT;
	b16 shouldCheckNextTrack;
	b16 finalUnlockState;
	s16 difficultyIndex;
	s16 trackIndex;
	s16 *firstUnlockBit;
	s16 *innerFirstUnlockBit;
	s16 *firstUnlockBitCopy;
	struct MenuRow *difficultyRow;
	u32 *unlockWord;
	s32 unlockBit;
	u32 isUnlocked;
	s32 lngIndex;
	s32 signedDifficultyIndex;
	s32 stringIndexOffset;

	difficultyMenu = &MM_MENU_DIFFICULTY;
	difficultyIndex = 0;
	firstUnlockBits = MM_CUP_DIFFICULTY_FIRST_UNLOCK_BIT;
	progress = &GAME_PROGRESS;
	gGT = GAME_TRACKER;

	// check 3 modes (easy, medium, hard)
	for (/**/; difficultyIndex < MM_DIFFICULTY_COUNT; difficultyIndex++)
	{
		firstUnlockBit = (s16 *)((u32)(difficultyIndex * sizeof(*firstUnlockBits)) + (uintptr_t)firstUnlockBits);
		firstUnlockBitCopy = firstUnlockBit;

		// if negative (for EASY row), skip
		if (*firstUnlockBit < 0)
		{
			continue;
		}

		// assume unlocked
		shouldCheckNextTrack = 1;
		trackIndex = 0;
		innerFirstUnlockBit = firstUnlockBitCopy;

		// check 4 bits starting at bitIndex,
		// one for each track in cup
		for (/**/; trackIndex < MM_CUP_TRACK_COUNT; trackIndex++, shouldCheckNextTrack = (b16)isUnlocked)
		{
			isUnlocked = 0;

			// if not determined locked
			if (shouldCheckNextTrack)
			{
				unlockBit = (s32)*innerFirstUnlockBit + trackIndex;

				// check what is unlocked
				unlockWord = (u32 *)((u32)((unlockBit >> 5) * sizeof(*unlockWord)) + (uintptr_t)progress);
				isUnlocked = (unlockWord[1] >> (unlockBit & 0x1f)) & 1;
			}
		}

		// get current value of lng index,
		// for easy, medium, hard
		signedDifficultyIndex = (s16)difficultyIndex;
		CTR_PSX_KEEP_VALUE(signedDifficultyIndex);
		stringIndexOffset = signedDifficultyIndex * sizeof(s16);
		{
			register s16 *stringIndices CTR_PSX_REGISTER("$2");

			CTR_PSX_LOAD_SYMBOL_PAGE_AFTER(stringIndices, MM_CUP_DIFFICULTY_STRING_INDEX_ASM_NAME, stringIndexOffset);
			CTR_PSX_ADD_SYMBOL_LOW(stringIndices, stringIndices, MM_CUP_DIFFICULTY_STRING_INDEX_ASM_NAME, MM_CUP_DIFFICULTY_STRING_INDEX);
			lngIndex = *(s16 *)((u32)stringIndexOffset + (uintptr_t)stringIndices);
		}
		difficultyRow = (struct MenuRow *)((u32)(signedDifficultyIndex * sizeof(*difficultyRow)) + (uintptr_t)difficultyMenu->rows);
		finalUnlockState = shouldCheckNextTrack;
		isUnlocked = 0;

		if (
		// if locked
#ifdef CTR_NATIVE
		    ((u32)(u16)finalUnlockState == isUnlocked) &&
#else
		    (finalUnlockState == isUnlocked) &&
#endif

		    // If you're in Arcade mode
		    ((gGT->gameMode1 & ARCADE_MODE) != isUnlocked) &&

		    // if you are in Arcade or VS cup
		    ((gGT->gameMode2 & CUP_ANY_KIND) != isUnlocked))
		{
			// use high bits for "LOCKED"
			lngIndex |= MENU_ROW_LOCKED;
		}

		// save new value
		difficultyRow->stringIndex = lngIndex;
	}
}
void MM_MenuProc_Difficulty(struct RectMenu *menu)
{
	register struct RectMenu *menuOwner CTR_PSX_REGISTER("$4") = menu;
	struct RectMenu *selectedMenu;
	s16 row;

	selectedMenu = menu;
	row = selectedMenu->rowSelected;

	// if uninitialized
	if (row == -1)
	{
		goto UNINITIALIZED;
	}

	if (row < -1)
	{
		return;
	}

	// if you are on a valid row
	if (row >= MM_DIFFICULTY_COUNT)
	{
		return;
	}

	// set difficulty to value, from array of fixed difficulty values
	GAME_TRACKER->arcadeDifficulty = MM_CUP_DIFFICULTY_SPEED[row];

#ifdef CTR_NATIVE
	MM_SpeedClass_Open(selectedMenu);
	return;
#endif

	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
	MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;

	selectedMenu->state |= ONLY_DRAW_TITLE;
	return;

UNINITIALIZED:
	menuOwner->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
	return;
}

void MM_MenuProc_SingleCup(struct RectMenu *menu)
{
	struct RectMenu *previousMenuOwner;
	s16 row;

	previousMenuOwner = menu;
	row = menu->rowSelected;

	if (row == -1)
	{
		goto UNINITIALIZED;
	}

	if (row < -1)
	{
		return;
	}

	if (row >= MM_RACE_TYPE_SELECTABLE_ROWS)
	{
		return;
	}

	// disable Cup mode
	GAME_TRACKER->gameMode2 &= ~(CUP_ANY_KIND);

	// if you choose cup mode
	if (menu->rowSelected != 0)
	{
		// enable cup mode
		GAME_TRACKER->gameMode2 |= CUP_ANY_KIND;

#ifdef CTR_AP
		// AP QoL: one-lap cup races (slot_data ctr_options.one_lap_cups).
		// This is the choke point where a race is known to be a cup, and
		// cups skip the lap-selection menu, so numLaps set here persists
		// into the cup's races. Mirrors the vanilla CHEAT_ONELAP effect
		// (numLaps = 1) but scoped to cups only; single races re-derive
		// numLaps in MM_TrackSelect, boss/trial races are unaffected.
		// Absent key -> ctr_cfg.one_lap_cups 0 -> vanilla lap counts.
		if (ctr_cfg_active() && ctr_cfg.one_lap_cups)
		{
			GAME_TRACKER->numLaps = 1;
		}
#endif
	}

	menu->state |= ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY;

	// if mode is Arcade
	if ((GAME_TRACKER->gameMode1 & ARCADE_MODE) != 0)
	{
		// set next menu to 1P+2P select
		menu->ptrNextBox_InHierarchy = &MM_MENU_PLAYERS_1P2P;
		MM_CHARACTER_SELECT_TRANSITION_STATE = IN_MENU;
		return;
	}

	// if mode is VS

	// set next menu to 2P+3P+4P (vs or battle)
	menu->ptrNextBox_InHierarchy = &MM_MENU_PLAYERS_2P3P4P;
	MM_CHARACTER_SELECT_TRANSITION_STATE = EXITING_MENU;
	return;

UNINITIALIZED:
	previousMenuOwner->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
}

void MM_MenuProc_NewLoad(struct RectMenu *menu)
{
	// row number
	s16 row;

	row = menu->rowSelected;

	switch (row)
	{
	case 0:
		// MM_Title transitioning out
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

		// New was chosen
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_ADV_NEW;

		menu->state |= ONLY_DRAW_TITLE;
		return;

	case 1:
		// MM_Title transitioning out
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;

		// Load was chosen
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_ADV_LOAD;

		menu->state |= ONLY_DRAW_TITLE;
		return;

	case -1:
		menu->ptrPrevBox_InHierarchy->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
		return;

	default:
		return;
	}
}

struct RectMenu *MM_AdvNewLoad_GetMenuPtr(void)
{
	// menu for new/load
	return &MM_MENU_ADVENTURE;
}

void MM_ResetAllMenus(void)
{
	u16 menuIndex;
	for (menuIndex = 0; menuIndex < MM_MENU_RESET_COUNT; menuIndex++)
	{
#ifdef CTR_NATIVE
		struct RectMenu *menu = MM_MENU_POINTERS[(s16)menuIndex];

		// NOTE(aalhendi): Retail resets one menu per array slot; native walks
		// chained menus because overlay 230 data is not reloaded.
		do
		{
			struct RectMenu *next = menu->ptrNextBox_InHierarchy;

			menu->state |= RECTMENU_CLOSE_TRANSIENT;
			menu->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
			menu->ptrNextBox_InHierarchy = 0;
			menu->ptrPrevBox_InHierarchy = 0;

			menu = next;
		} while (menu != 0);
#else
		MM_MENU_POINTERS[(s16)menuIndex]->state |= RECTMENU_CLOSE_TRANSIENT;
		MM_MENU_POINTERS[(s16)menuIndex]->state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
		MM_MENU_POINTERS[(s16)menuIndex]->ptrNextBox_InHierarchy = 0;
		MM_MENU_POINTERS[(s16)menuIndex]->ptrPrevBox_InHierarchy = 0;
#endif
	}

	// unused
	sdata_static.framesRemainingInMenu = MM_MENU_RESET_DONE_FRAMES;
}

void MM_JumpTo_Title_Returning(void)
{
	// return to main menu from another menu
	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_RETURNING;

	// return to main menu
	MM_DESIRED_MENU = &MM_MENU_MAIN;

	MM_TITLE_MENU_TRANSITION_FRAME = FPS_DOUBLE(MM_TITLE_TRANSITION_DURATION);
}

void MM_JumpTo_Title_FirstTime(void)
{
	register struct GameTracker *gGT CTR_PSX_REGISTER("$4");
	register struct RectMenu *mainMenu CTR_PSX_REGISTER("$5");

	MM_ResetAllMenus();

	MainStats_ClearBattleVS();

	// open Main Menu for the first time
	mainMenu = &MM_MENU_MAIN;
	MM_ACTIVE_MENU = mainMenu;

	MM_TITLE_INTRO_FRAME = 0;
	gGT = GAME_TRACKER;

	// first time in main menu
	// (play crash trophy anim)
	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_INTRO;

	// reset countdown clock for battle or crystal challenge
	gGT->originalEventTime = TITLE_INITIAL_EVENT_TIME;

	mainMenu->state &= ~(EXECUTE_FUNCPTR | ONLY_DRAW_TITLE);
	mainMenu->state |= DISABLE_INPUT_ALLOW_FUNCPTRS;

	// distance to screen (perspective)
	gGT->pushBuffer[0].distanceToScreen_PREV = TITLE_DEFAULT_DISTANCE_TO_SCREEN;
	gGT->pushBuffer[0].distanceToScreen_CURR = TITLE_DEFAULT_DISTANCE_TO_SCREEN;
	gGT->gameMode1 &= ~(TIME_TRIAL);
}

void MM_JumpTo_BattleSetup(void)
{
	register struct RectMenu *menu CTR_PSX_REGISTER("$4");

	// Go to battle setup
	menu = &MM_MENU_BATTLE_WEAPONS;
	MM_ACTIVE_MENU = menu;

	menu->state &= ~(ONLY_DRAW_TITLE);

	MM_Battle_Init();
}

void MM_JumpTo_TrackSelect(void)
{
	register struct RectMenu *menu CTR_PSX_REGISTER("$4");

	// return to track selection
	menu = &MM_MENU_TRACK_SELECT;
	MM_ACTIVE_MENU = menu;

	menu->state &= ~(ONLY_DRAW_TITLE);

	MM_TrackSelect_Init();
}

void MM_JumpTo_Characters(void)
{
	register struct RectMenu *menu CTR_PSX_REGISTER("$4");

	// return to character selection
	menu = &MM_MENU_CHARACTER_SELECT;
	MM_ACTIVE_MENU = menu;

	menu->state &= ~(ONLY_DRAW_TITLE);

	MM_Characters_RestoreIDs();
}

void MM_JumpTo_Scrapbook(void)
{
	register struct RectMenu *menu CTR_PSX_REGISTER("$4");

	// go to scrapbook
	menu = &MM_MENU_SCRAPBOOK;
	MM_ACTIVE_MENU = menu;

	menu->state &= ~(ONLY_DRAW_TITLE);

	MM_Scrapbook_Init();
}
