#include <common.h>

#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_tracks.h>
#endif
#ifdef CTR_CUSTOM_PACKAGES
#include <platform/native_custom_offline.h>
#include <platform/native_custom_package.h>
#include <platform/native_custom_identity.h>
#include <platform/native_custom_state_identity.h>
#include <platform/native_custom_records.h>
#include <platform/native_custom_tracks_policy.h>
CTR_STATIC_ASSERT(sizeof(((struct GameTracker *)0)->lapTime) / sizeof(int) == CTR_OFFLINE_MAX_LAPS);

// A package chosen on the Arcade or Time Trial custom
// pages races only as a single race on its host slot (Arcade with one or two
// players, VS with two to four, both CTR_OFFLINE_MODE_ARCADE) or a Time Trial,
// and only in the mode it was started for. Every other mode on that slot loads
// retail bytes. VS is the race with no mode flag of its own.
static int MainRaceTrack_OfflineModeOf(u32 gameMode1, u32 gameMode2, int numPlayers)
{
	if (numPlayers < 1 || numPlayers > 4 || (gameMode2 & CUP_ANY_KIND))
		return 0;
	if ((gameMode1 & RELIC_RACE) && numPlayers == 1 &&
	    !(gameMode1 & (ADVENTURE_MODE | ADVENTURE_CUP | ADVENTURE_ARENA | TIME_TRIAL | ARCADE_MODE |
	                   BATTLE_MODE | CRYSTAL_CHALLENGE)))
		return CTR_OFFLINE_MODE_RELIC;
	if (((gameMode1 & ARCADE_MODE) || numPlayers >= 2) &&
	    !(gameMode1 & (ADVENTURE_MODE | ADVENTURE_CUP | ADVENTURE_ARENA | TIME_TRIAL | BATTLE_MODE)))
		return CTR_OFFLINE_MODE_ARCADE;
	if ((gameMode1 & TIME_TRIAL) && numPlayers == 1 &&
	    !(gameMode1 & (ADVENTURE_MODE | ADVENTURE_CUP | ADVENTURE_ARENA | ARCADE_MODE | BATTLE_MODE |
	                   RELIC_RACE | CRYSTAL_CHALLENGE)))
		return CTR_OFFLINE_MODE_TIME_TRIAL;
	return 0;
}

// The race mode of the level that is loaded (or loading past stage 0). The
// player count is live only from LOAD_TenStages stage 0 on, which copies
// numPlyrNextGame into numPlyrCurrGame (LOAD_TenStages.c:118); every hook
// below that uses this runs after it (BIGFILE reads, load finished, restart,
// race finished, author mode).
static int MainRaceTrack_OfflineSingleRaceMode(void)
{
	struct GameTracker *gGT = sdata->gGT;
	return MainRaceTrack_OfflineModeOf(gGT->gameMode1, gGT->gameMode2, gGT->numPlyrCurrGame);
}

// The race mode of the level MainRaceTrack_StartLoad is about to load. The
// mode bits are final there (MainMain.c:252-259 applies Loading.OnBegin just
// before the call), but the player count is not: on the menu the engine keeps
// numPlyrCurrGame at 4 and the chosen count in numPlyrNextGame
// (LOAD_TenStages.c:163-166), until stage 0 of this load copies it over.
static int MainRaceTrack_OfflinePendingRaceMode(void)
{
	struct GameTracker *gGT = sdata->gGT;
	return MainRaceTrack_OfflineModeOf(gGT->gameMode1, gGT->gameMode2, gGT->numPlyrNextGame);
}

static const char *MainRaceTrack_OfflineModeName(int mode)
{
	if (mode == CTR_OFFLINE_MODE_RELIC) return "Relic Race";
	return mode == CTR_OFFLINE_MODE_TIME_TRIAL ? "Time Trial"
	       : mode == CTR_OFFLINE_MODE_ARCADE   ? "Arcade"
	                                           : "another mode";
}

// One log line per custom load: the mode the custom page started the race
// for, and the raw engine state at StartLoad and at load finished, so a run
// shows what the mode check saw. Filled at StartLoad, written at load finished
// (or into the refusal line).
static struct
{
	int pending;
	u32 gameMode1, gameMode2;
	int numPlyrCurrGame, numPlyrNextGame, mode;
} s_offlineLoadTrace;

static void MainRaceTrack_OfflineTraceText(char *out, size_t size)
{
	snprintf(out, size, "load start gameMode1=%08x gameMode2=%08x players %d next %d -> %s",
	         (unsigned)s_offlineLoadTrace.gameMode1, (unsigned)s_offlineLoadTrace.gameMode2,
	         s_offlineLoadTrace.numPlyrCurrGame, s_offlineLoadTrace.numPlyrNextGame,
	         MainRaceTrack_OfflineModeName(s_offlineLoadTrace.mode));
}

int MainRaceTrack_OfflineCustomLoad(void)
{
	return CustomOffline_RuntimeServing(sdata->gGT->levelID, MainRaceTrack_OfflineSingleRaceMode());
}

int MainRaceTrack_OfflineNavIdentity(unsigned char uuid[16], unsigned int *revision)
{
	struct CustomStateIdentity identity;

	if (!MainRaceTrack_OfflineCustomLoad())
		return 0;
	CustomOffline_RuntimeStateIdentity(&identity);
	if (identity.kind != CTR_CUSTOM_STATE_PACKAGE || !CustomTrackPolicy_ParseNavUuid(identity.uuid, uuid))
		return 0;

	*revision = CustomTrackPolicy_NavRevision(identity.levSha256);
	return *revision != 0;
}

// Engine hooks for the custom runtime. They hand it the engine's race mode
// (CTR_OFFLINE_MODE_*), which is what CustomOffline_RuntimeServing compares
// with the mode the runtime started for. Passing the serving yes/no instead
// (1) matched Arcade by accident and never Time Trial (2), so a custom Time
// Trial read Roo's Tubes from the disc under the custom identity.
int MainRaceTrack_OfflineRuntimeFile(int subfileIndex, size_t *size)
{
	return CustomOffline_RuntimeFile(subfileIndex, sdata->gGT->levelID, MainRaceTrack_OfflineSingleRaceMode(), size);
}

void MainRaceTrack_OfflineLoadFinished(void)
{
	struct GameTracker *gGT = sdata->gGT;
	char start[160], line[384];
	int mode = MainRaceTrack_OfflineSingleRaceMode();

	CustomOffline_OnLoadFinished(gGT->levelID, mode);
	if (!s_offlineLoadTrace.pending)
		return;
	s_offlineLoadTrace.pending = 0;
	MainRaceTrack_OfflineTraceText(start, sizeof start);
	snprintf(line, sizeof line,
	         "[CustomTracks] custom load for %s: %s; load finished gameMode1=%08x gameMode2=%08x players %d -> %s; "
	         "package served: %s\n",
	         MainRaceTrack_OfflineModeName(CustomOffline_RuntimeMode()), start, (unsigned)gGT->gameMode1,
	         (unsigned)gGT->gameMode2, gGT->numPlyrCurrGame, MainRaceTrack_OfflineModeName(mode),
	         CustomOffline_RuntimeLoaded() ? "yes" : "no");
	CustomTrack_Log(line);
}

void MainRaceTrack_OfflineResidentRestart(void)
{
	CustomOffline_OnResidentRestart(sdata->gGT->levelID, MainRaceTrack_OfflineSingleRaceMode());
}

void MainRaceTrack_OfflineRaceFinished(int humanDriver)
{
	CustomOffline_OnRaceFinished(sdata->gGT->levelID, MainRaceTrack_OfflineSingleRaceMode(), humanDriver);
}

// A custom race whose package the host slot would not serve is refused before
// anything loads: racing the slot's retail geometry (Roo's Tubes) under the
// custom identity must never happen. One log line says why, the runtime ends,
// and the menu comes back on the track list. Returns 1 when refused. It also
// records the load's starting state for the load-finished log line.
static int MainRaceTrack_OfflineRefuseLoad(int levelID)
{
	struct GameTracker *gGT = sdata->gGT;
	char reason[128], start[160], line[384];
	int mode = CustomOffline_RuntimeMode();
	int pending = MainRaceTrack_OfflinePendingRaceMode();

	// A custom load is one of the host slot while the runtime is active: the
	// runtime's own mode always matches itself, so this is "levelID is the host".
	s_offlineLoadTrace.pending = CustomOffline_RuntimeServing(levelID, mode);
	s_offlineLoadTrace.gameMode1 = gGT->gameMode1;
	s_offlineLoadTrace.gameMode2 = gGT->gameMode2;
	s_offlineLoadTrace.numPlyrCurrGame = gGT->numPlyrCurrGame;
	s_offlineLoadTrace.numPlyrNextGame = gGT->numPlyrNextGame;
	s_offlineLoadTrace.mode = pending;

	if (!CustomOffline_RuntimeRefusal(levelID, pending, reason, sizeof reason))
		return 0;
	s_offlineLoadTrace.pending = 0;
	MainRaceTrack_OfflineTraceText(start, sizeof start);
	snprintf(line, sizeof line, "[CustomTracks] custom %s refused: %s; back to the track list (%s)\n",
	         mode == CTR_OFFLINE_MODE_TIME_TRIAL ? "Time Trial" : "Arcade race", reason, start);
	CustomTrack_Log(line);
	CustomOffline_EndRuntime();
	sdata->mainMenuState = MAIN_MENU_TRACK_SELECT;
	sdata->gGT->gameMode1 |= MAIN_MENU;
	return 1;
}

// The level id identity-keyed code should see: CTR_CUSTOM_LEVEL_ID during a
// custom-page race, the engine's level id otherwise. The host slot stays the
// BIGFILE loading vehicle in gGT->levelID; this is what everything else uses.
int MainRaceTrack_IdentityLevelID(void)
{
	return CustomIdentity_LevelID(sdata->gGT->levelID, MainRaceTrack_OfflineCustomLoad());
}

// A Time Trial on a custom track: its best times and ghost go to
// custom-records/ (game/TimeTrialRecords.c), never to the memory card or the
// retail high-score table.
int MainRaceTrack_OfflineCustomTimeTrial(void)
{
	return MainRaceTrack_OfflineCustomLoad() && MainRaceTrack_OfflineSingleRaceMode() == CTR_OFFLINE_MODE_TIME_TRIAL;
}

// The records key of the active package: UUID, LEV and VRM digests, laps,
// Classic (game/TimeTrialRecords.c sets the class). Valid from the moment the
// custom page starts the runtime, so the ghost can be read in the menu before
// the level loads.
int MainRaceTrack_CustomRecordKey(struct CustomRecordKey *key)
{
	struct CustomStateIdentity id;
	CustomOffline_RuntimeStateIdentity(&id);
	return CustomOffline_RuntimeMode() == CTR_OFFLINE_MODE_TIME_TRIAL && id.kind == CTR_CUSTOM_STATE_PACKAGE &&
	       CustomRecords_MakeKey(key, id.uuid, id.levSha256, id.vrmSha256, (unsigned int)CustomOffline_RuntimeLaps());
}

// The running package's full UTF-8 title, or NULL outside a custom race.
// UI_TrackName adapts it to the byte-oriented game font.
const char *MainRaceTrack_OfflineCustomTitle(void)
{
	static char s_title[641];
	struct CustomPackageManifest manifest;

	if (!MainRaceTrack_OfflineCustomLoad() || !CustomOffline_RuntimeManifest(&manifest))
		return NULL;
	snprintf(s_title, sizeof s_title, "%s", manifest.title);
	return s_title;
}
#endif

// NOTE(aalhendi): The unit's resident binding names the existing requested-level
// slot; native and unbound PSX code use the canonical loading field.
#ifndef MAIN_REQUESTED_LEVEL
#define MAIN_REQUESTED_LEVEL (sdata->Loading.Lev_ID_To_Load)
#endif

void MainRaceTrack_StartLoad(s16 levelID)
{
	// clear backup,
	// keep music,
	// destroy "most" fx, let menu fx play to end
	howl_StopAudio(1, 0, 0);

	ElimBG_Deactivate(sdata->gGT);

#ifdef CTR_AP
	// A4-58: the hub save box (green menu, profile page, shop page, icon
	// thread) closes before the hub's pools are rebuilt.
	AP_HubSaveBoxCloseForLoad();
#endif

#ifdef CTR_CUSTOM_PACKAGES
	if (MainRaceTrack_OfflineRefuseLoad(levelID))
		levelID = MAIN_MENU_LEVEL;
	// The package's own lap count, from its pinned race settings.
	if (CustomOffline_RuntimeServing(levelID, MainRaceTrack_OfflinePendingRaceMode()))
		sdata->gGT->numLaps = CustomOffline_RuntimeLaps();
	// Leaving the host slot ends the custom race here, not at the request: the
	// custom geometry stays resident and the race frames keep running on it
	// until the checkered flag covers the screen, and they must keep the custom
	// identity (no Roo's Tubes ambience or bubbles) until it is replaced.
	CustomOffline_OnLoadStarting(levelID);
#endif
	LOAD_LevelFile(levelID);
	return;
}

void MainRaceTrack_RequestLoad(s16 levelID)
{
	struct GameTracker *gt = GAME_TRACKER;

#if defined(CTR_NATIVE)
	if (levelID == MAIN_MENU_LEVEL)
		gNativeGhostChallengeClassic = 0;
#endif

#ifdef CTR_AP
    AP_CupSweepOnLoadRequested(levelID);
#ifdef CTR_CUSTOM_PACKAGES
	if (levelID == MAIN_MENU_LEVEL && CustomOffline_RuntimeMode() == CTR_OFFLINE_MODE_RELIC)
	{
		sdata->Loading.OnBegin.RemBitsConfig0 |= RELIC_RACE;
		if (sdata->mainMenuState == MAIN_MENU_CHARACTERS || sdata->mainMenuState == MAIN_MENU_TRACK_SELECT)
			sdata->Loading.OnBegin.AddBitsConfig0 |= ARCADE_MODE;
	}
#endif
#ifdef CTR_CUSTOM_TRACKS
    AP_ContentCupOnLoadRequested(levelID); // #133 PR 5
#endif
#endif
#ifdef CTR_CUSTOM_PACKAGES
	// A retry keeps the custom race. Leaving the host slot ends it only when
	// the load starts (MainRaceTrack_StartLoad).
	CustomOffline_OnLoadRequested(levelID);
#endif
	// Turn off HUD
	gt->hudFlags &= HUD_FLAG_CLEAR_RACE_HUD_MASK;

	if (RaceFlag_IsFullyOffScreen() == 1)
	{
		RaceFlag_BeginTransition(1);
	}
	RaceFlag_ResetTextAnim();

	sdata->Loading.stage = LOAD_REQUESTED;
	MAIN_REQUESTED_LEVEL = levelID;
#ifdef CTR_CUSTOM_TRACKS
	// Every level request passes through here, so this is where the Cortex
	// Vortex pad-track serving state (schema 15) consumes the entry site's
	// explicit selection, or ends when anything other than LevelID 13 loads.
	// See include/platform/native_cortex_track_latch.h.
	CustomTrack_CortexTrackOnRequestLoad(levelID);
	CustomTrack_OnRaceLoadRequested(levelID);
#endif
	return;
}
