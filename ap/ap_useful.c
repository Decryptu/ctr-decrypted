#ifdef CTR_AP

#include <common.h>
#include <stdio.h>
#include <string.h>

#include "ap_file_writer.h"
#include "ap_hooks.h"
#include "ap_navrec.h"
#include "ap_net.h"
#include "ap_useful.h"
#include "ap_useful_logic.h"

#define AP_USEFUL_FILE "ctr-ap-useful.txt"

static unsigned g_usefulReceived;
static unsigned g_usefulApplied;
static char g_usefulSeed[128];
static char g_usefulSlot[64];
static int g_usefulCountdownSeen;

static void AP_UsefulLoad(void)
{
	FILE *f;
	char line[320];
	g_usefulReceived = 0;
	g_usefulApplied = 0;
	g_usefulSeed[0] = '\0';
	g_usefulSlot[0] = '\0';
	(void)ap_net_seed_name(g_usefulSeed, sizeof g_usefulSeed);
	(void)ap_net_slot_name(g_usefulSlot, sizeof g_usefulSlot);
	f = fopen(AP_USEFUL_FILE, "r");
	if (f == 0) return;
	while (fgets(line, sizeof line, f))
	{
		char seed[128], slot[64];
		unsigned applied;
		if (sscanf(line, "%127[^\t]\t%63[^\t]\t%u", seed, slot, &applied) == 3 &&
		    !strcmp(seed, g_usefulSeed) && !strcmp(slot, g_usefulSlot))
		{
			g_usefulApplied = applied & 7u;
			break;
		}
	}
	fclose(f);
}

static void AP_UsefulStore(void)
{
	FILE *f;
	char rows[AP_USEFUL_ROW_CAP][AP_USEFUL_ROW_BYTES];
	char line[AP_USEFUL_ROW_BYTES];
	char text[AP_USEFUL_ROW_CAP * AP_USEFUL_ROW_BYTES];
	size_t length = 0;
	int count = 0, i;
	if (!g_usefulSeed[0] || !g_usefulSlot[0]) return;
	f = fopen(AP_USEFUL_FILE, "r");
	if (f)
	{
		while (fgets(line, sizeof line, f))
		{
			char seed[128], slot[64];
			unsigned applied;
			if (sscanf(line, "%127[^\t]\t%63[^\t]\t%u", seed, slot, &applied) == 3 &&
			    (strcmp(seed, g_usefulSeed) || strcmp(slot, g_usefulSlot)))
				count = AP_UsefulRowPush(rows, count, AP_USEFUL_ROW_CAP, line);
		}
		fclose(f);
	}
	snprintf(line, sizeof line, "%s\t%s\t%u\n", g_usefulSeed, g_usefulSlot, g_usefulApplied);
	count = AP_UsefulRowPush(rows, count, AP_USEFUL_ROW_CAP, line);
	for (i = 0; i < count; i++)
	{
		const size_t n = strlen(rows[i]);
		memcpy(text + length, rows[i], n);
		length += n;
	}
	if (!ap_file_writer_replace_file(AP_USEFUL_FILE, text, length))
		AP_LogLine("[AP USEFUL] could not write " AP_USEFUL_FILE "\n");
}

void AP_UsefulConnectReset(void)
{
	AP_UsefulLoad();
	g_usefulCountdownSeen = 0;
}

void AP_UsefulReceive(int effect)
{
	g_usefulReceived = AP_UsefulReceiveBit(g_usefulReceived, effect);
}

static int AP_UsefulRaceActive(struct GameTracker *gGT)
{
	int forbidden = START_OF_RACE | END_OF_RACE | MAIN_MENU | GAME_CUTSCENE |
	                PAUSE_ALL;
	return LOAD_IsOpen_RacingOrBattle() && g_usefulCountdownSeen &&
	       gGT->trafficLightsTimer < 1 && !(gGT->gameMode1 & forbidden);
}

void AP_UsefulTick(struct GameTracker *gGT)
{
	static const int weaponIDs[AP_USEFUL_ITEM_COUNT] = {6, 7, 0xc};
	static const char *names[AP_USEFUL_ITEM_COUNT] = {
		"Passive Shield", "Invincibility Mask", "Invisibility"
	};
	struct Driver *driver;
	unsigned pending;
	int effect;
	char msg[96];
	if (!gGT) return;
	if (!LOAD_IsOpen_RacingOrBattle() || (gGT->gameMode1 & END_OF_RACE))
		g_usefulCountdownSeen = 0;
	else if (gGT->trafficLightsTimer >= 1)
		g_usefulCountdownSeen = 1;
	if (!AP_UsefulRaceActive(gGT)) return;
	driver = gGT->drivers[0];
	if (!driver) return;
	pending = AP_UsefulPendingMask(g_usefulReceived, g_usefulApplied);
	for (effect = 0; effect < AP_USEFUL_ITEM_COUNT; effect++)
	{
		unsigned bit = 1u << effect;
		if (!(pending & bit)) continue;
		// Shield and Mask are itemsanity weapons. Keep their one-shot effects
		// pending until the corresponding weapon unlock is owned; invisibility
		// is outside that frozen weapon set and is therefore always available.
		if (!AP_ItemsanityWeaponAvailable(weaponIDs[effect])) continue;
		if (weaponIDs[effect] == 7)
		{
			AP_NavRec_NoteItemFire(driver, 7);
			if (VehPickupItem_MaskUseWeapon(driver, 1))
				AP_NavRec_NoteBoostGrant(AP_NAVREC_GRANT_MASK);
		}
		else
			VehPickupItem_ShootNow(driver, weaponIDs[effect], 0);
		g_usefulApplied |= bit;
		AP_UsefulStore();
		snprintf(msg, sizeof msg, "[AP USEFUL] applied %s\n", names[effect]);
		AP_LogLine(msg);
	}
}

#endif
