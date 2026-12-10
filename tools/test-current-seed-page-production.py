"""The Seed tab cannot trap the player (#133 PR 7).

Compiles game/230/MM_CurrentSeed.c, the Seed tab of the Mods screen in a
content-plan room, with stub drawing and a stub room behind the real
decisions in ap/ap_seed_content_logic.h, and drives it frame by frame.

Cases:
  1. a room without a content plan (legacy or none) draws nothing and never
     holds Back,
  2. Back (Triangle) leaves the Mods screen except while the install overview
     is open; then it only closes the overview,
  3. Cross opens the overview only when there is something to download;
     otherwise the reason is shown and Back still leaves,
  4. Cross in the overview starts the install once and closes the overview,
  5. on another tab of the Mods screen (s_modsSeed 0) Back is never held,
  6. the overview closes itself when the room changes under it,
  7. Up / Down wrap through the rows; leaving and coming back starts clean,
  8. L2 rescans, as it refreshes on every tab, except while an install runs,
  9. every line of the page and of the install question, with long names
     and messages, fits the Mods screen's frame: x 24 to 488 at the retail
     small font's 13 pixels a letter, and nothing below y 196. The page draws
     through the real shared layout (game/230/MM_ModsPanel.c, MM_CustomText.c),
 10. an install that finishes asks for a rescan of the package library, so
     the Installed tab lists what the Seed tab installed; an idle frame does not,
 11. Square opens the selected track's options; Back is held for them and
     goes back one level at a time; Required files, Installed copies and Seed
     identity open a text view that fits the frame and pages with Up / Down;
     Open source page opens the track's Project Saphi page, found by name in
     the installed library when the room names no Saphi id.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
page = (root / "game/230/MM_CurrentSeed.c").read_text(encoding="utf-8")
# The page includes ap/ap_net.h by its game path; the prelude stubs what it uses.
page = page.replace('#include "../../ap/ap_net.h"', "", 1)
layout = ((root / "game/230/MM_CustomText.c").read_text(encoding="utf-8") +
          (root / "game/230/MM_ModsPanel.c").read_text(encoding="utf-8"))
# The name match the Seed tab shares with the Mods lists.
manager = (root / "game/230/MM_CustomManager.c").read_text(encoding="utf-8")
match_at = manager.index("static int MM_CustomSearchMatch(const char *text, const char *query)\n{")
layout += manager[match_at:manager.index("\n}\n", match_at) + 3]

prelude = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "ap/ap_seed_content_logic.h"
typedef struct { short x, y, w, h; } RECT;
enum { FONT_BIG = 1, FONT_SMALL = 2 };
enum { ORANGE = 0, WHITE = 4, RED = 3, GRAY = 5, JUSTIFY_CENTER = 0x8000, JUSTIFY_RIGHT = 0x4000, TRANS_50_DECAL = 1 };
enum { BTN_UP = 0x1, BTN_DOWN = 0x2, BTN_CROSS = 0x10 | 0x4000, BTN_SQUARE = 0x20 | 0x8000, BTN_CIRCLE = 0x40,
       BTN_R1 = 0x400, BTN_L1 = 0x800, BTN_L2 = 0x100, BTN_START = 0x1000, BTN_TRIANGLE = 0x40000 };
struct GamepadBuffer { int buttonsTapped; };
struct PrimMem { int unused; };
struct DB { struct PrimMem primMem; };
struct GameTracker { unsigned int timer; struct DB *backBuffer; };
struct { struct GameTracker *gGT; int menuRowHighlight_Normal; } sdata_s;
#define sdata (&sdata_s)
static struct DB db;
static struct GameTracker gt = { 0, &db };
static int draws;
static int outside;          /* lines drawn outside the frame */
static char outside_text[200];
int DecalFont_GetLineWidth(char *s, short font) { (void)font; return (int)strlen(s) * 13; }
void DecalFont_DrawLineOT(char *s, int x, int y, int font, int flags, uint32_t *ot)
{
	int w = DecalFont_GetLineWidth(s, (short)font), left = x;
	(void)ot;
	if (flags & JUSTIFY_CENTER) left = x - w / 2;
	else if (flags & JUSTIFY_RIGHT) left = x - w;
	if (left < 24 || left + w > 488 || y > 196)
	{
		if (!outside) snprintf(outside_text, sizeof outside_text, "%s at x %d..%d y %d", s, left, left + w, y);
		outside++;
	}
	draws++;
}
/* Button hints keep their PlayStation glyphs here (platform/native_menu.c maps them). */
char *NativeMenu_Labels(const char *hint) { return (char *)hint; }
void OtherFX_Play(int a, int b) { (void)a; (void)b; }
void CTR_Box_DrawClearBox(RECT *r, int *c, int t, uint32_t *ot, struct PrimMem *pm) { (void)r; (void)c; (void)t; (void)ot; (void)pm; }
static void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot) { (void)x; (void)y; (void)h; (void)total; (void)visible; (void)top; (void)ot; }
void RECTMENU_DrawInnerRect(RECT *r, int x, uint32_t *ot) { (void)r; (void)x; (void)ot; }
static int s_contentSearchEditing;
static char s_saphiQuery[81];
/* ap/ap_net.h: the slot the footer names. */
#define AP_NET_H
int ap_net_slot_name(char *buf, int n) { snprintf(buf, (size_t)n, "%s", "Decrypt"); return 1; }
int ap_net_seed_name(char *buf, int n) { snprintf(buf, (size_t)n, "%s", "Seed42"); return 1; }
int AP_Solo_SessionActive(void) { return 0; }
/* The installed library and the catalogue the options search by name. */
#define CTR_CUSTOM_TRACKS
#include <platform/native_custom_track_library.h>
#include <platform/native_saphi_catalogue.h>
static struct CustomTrackLibraryEntry library_entries[2];
static struct CustomTrackLibrary s_contentLibrary = { .entries = library_entries };
static struct CustomSaphiCatalogue *s_saphiCatalogue;
size_t CustomSaphi_Count(const struct CustomSaphiCatalogue *c) { (void)c; return 0; }
const struct CustomSaphiRevision *CustomSaphi_Row(const struct CustomSaphiCatalogue *c, size_t i) { (void)c; (void)i; return NULL; }
static char opened_url[160];
int Platform_OpenURL(const char *url) { snprintf(opened_url, sizeof opened_url, "%s", url); return 1; }
static int s_customContentSection = 5;
static int s_modsSeed = 1; /* the Mods screen shows the Seed tab */
static int s_modsFromTitle = 1; /* opened from the title screen */
static int s_contentStoreWanted; /* the Installed list rescans */
'''

layout_end = r'''


/* The stub room. */
static int active = 1, busy, starts, rescans, plan_result = AP_SEED_PLAN_OK;
static struct AP_SeedContentRow room[3];
static int room_count = 3;
int AP_SeedContentActive(void) { return active; }
int AP_SeedContentRows(struct AP_SeedContentRow *rows, int max)
{
	int i;
	for (i = 0; i < room_count && i < max; i++) rows[i] = room[i];
	return i;
}
int AP_SeedContentInstallPreview(int *plan, int *count, uint64_t *bytes, char *reason, size_t size)
{
	if (plan_result != AP_SEED_PLAN_OK) { snprintf(reason, size, "refused %d", plan_result); return plan_result; }
	plan[0] = 0; *count = 1; *bytes = 2586568; reason[0] = 0;
	return AP_SEED_PLAN_OK;
}
int AP_SeedContentInstallStart(char *m, size_t n) { starts++; busy = 1; snprintf(m, n, "Downloading"); return 1; }
static int finish_on_tick; /* the next tick ends the running install */
int AP_SeedContentInstallTick(char *m, size_t n) { (void)m; (void)n; if (finish_on_tick) busy = 0; return busy; }
int AP_SeedContentInstallBusy(void) { return busy; }
void AP_CustomContentRescan(void) { rescans++; }
'''

tests = r'''
static int failures, checks;
static void expect(int ok, const char *what)
{
	checks++;
	if (!ok) { failures++; printf("FAIL: %s\n", what); }
}
/* 1 when the page drew this frame. */
static int frame(int buttons)
{
	struct GamepadBuffer pad = {buttons};
	int before = draws;
	gt.timer++;
	MM_CurrentSeed_Page(NULL, &pad);
	return draws != before;
}
/* What MM_MenuProc_Config does with Back this frame, before the page runs. */
static int back_leaves(void) { return !MM_CurrentSeed_ConsumesBack(s_customContentSection); }
int main(void)
{
	int i;
	sdata_s.gGT = &gt;
	for (i = 0; i < 3; i++)
	{
		memset(&room[i], 0, sizeof room[i]);
		snprintf(room[i].title, sizeof room[i].title, "Track %d", i);
		snprintf(room[i].folder, sizeof room[i].folder, "t%d", i);
		room[i].scan = i == 0 ? AP_SEED_SCAN_NOT_INSTALLED : AP_SEED_SCAN_READY;
		room[i].source = AP_SEED_SOURCE_SAPHI;
		room[i].locator.bigfile_index = -1;
	}

	/* 1. No content plan. */
	active = 0;
	expect(frame(0) == 0 && frame(BTN_CROSS) == 0 && back_leaves(), "no plan: nothing drawn, Back leaves");
	active = 1;

	/* 2-4. The overview. */
	expect(frame(0) == 1 && back_leaves(), "Current Seed draws; Back leaves");
	expect(frame(BTN_CROSS) == 1 && s_seedOverview && !back_leaves(), "Cross opens the overview; Back is held for it");
	expect(frame(BTN_TRIANGLE) == 1 && !s_seedOverview && back_leaves() && starts == 0, "Triangle closes it, installs nothing");
	frame(BTN_CROSS);
	expect(frame(BTN_CROSS) == 1 && starts == 1 && !s_seedOverview && back_leaves(), "Cross in the overview installs once and closes");
	expect(frame(BTN_CROSS) == 1 && starts == 1, "while installing, Cross only previews");
	busy = 0; s_seedOverview = 0;
	plan_result = AP_SEED_PLAN_MANUAL_ONLY;
	expect(frame(BTN_CROSS) == 1 && !s_seedOverview && back_leaves() && strstr(s_seedMessage, "refused") != NULL,
	       "nothing to download: the reason, no overview, Back leaves");
	plan_result = AP_SEED_PLAN_OK;

	/* 5. Another tab of the Mods screen. */
	frame(BTN_CROSS);
	s_modsSeed = 0;
	expect(s_seedOverview && back_leaves(), "on Tracks or Installed Back leaves, even with the overview left open");
	s_modsSeed = 1;
	frame(BTN_TRIANGLE);

	/* 6. The room changes under the overview. */
	frame(BTN_CROSS);
	plan_result = AP_SEED_PLAN_ALL_READY;
	expect(frame(0) == 1 && !s_seedOverview && back_leaves(), "the overview closes itself when nothing is left to install");
	plan_result = AP_SEED_PLAN_OK;
	frame(BTN_CROSS);
	active = 0;
	expect(back_leaves() && frame(0) == 0 && !s_seedOverview, "a room that drops its plan never holds Back");
	active = 1;

	/* 7. Selection and fresh visits. */
	s_seedSelected = 0;
	frame(BTN_UP);
	expect(s_seedSelected == 2, "Up wraps to the last row");
	frame(BTN_DOWN);
	expect(s_seedSelected == 0, "Down wraps to the first row");
	room_count = 1;
	s_seedSelected = 2;
	frame(0);
	expect(s_seedSelected == 0, "a shrinking room clamps the selection");
	room_count = 0;
	expect(frame(BTN_DOWN) == 1 && s_seedSelected == 0, "an empty list draws and does not move");
	room_count = 3;
	frame(BTN_CROSS);
	gt.timer += 100; /* the player left the page */
	expect(frame(0) == 1 && !s_seedOverview && s_seedMessage[0] == 0, "a fresh visit starts clean");

	/* 8. Rescan. */
	frame(BTN_L2);
	expect(rescans == 1 && strstr(s_seedMessage, "Rescanned") != NULL, "L2 rescans");
	busy = 1;
	frame(BTN_L2);
	expect(rescans == 1 && strstr(s_seedMessage, "Wait") != NULL, "no rescan while an install runs");
	gt.timer += 100;
	frame(0);
	expect(strstr(s_seedMessage, "Wait") != NULL, "a running install keeps its message across visits");
	busy = 0;

	/* 9. Layout: long names and messages stay inside the frame. */
	for (i = 0; i < 3; i++)
	{
		snprintf(room[i].title, sizeof room[i].title, "A Very Long Custom Track Title Number %d Deluxe", i);
		snprintf(room[i].author, sizeof room[i].author, "An Author With A Remarkably Long Name");
		snprintf(room[i].revision, sizeof room[i].revision, "12.345.6789");
	}
	room_count = 3;
	gt.timer += 100;
	outside = 0;
	frame(0);
	snprintf(s_seedMessage, sizeof s_seedMessage, "%s", "A message long enough to need cutting before it reaches the edge of the frame");
	frame(0);
	expect(outside == 0, "the page fits the frame");
	if (outside) printf("  first outside: %s\n", outside_text);
	outside = 0;
	frame(BTN_CROSS);
	frame(0);
	expect(s_seedOverview && outside == 0, "the install question fits the frame");
	if (outside) printf("  first outside: %s\n", outside_text);

	/* 10. A finished install rescans the library. */
	s_seedOverview = 0;
	s_contentStoreWanted = 0;
	busy = 0;
	frame(0);
	expect(!s_contentStoreWanted, "an idle frame asks for no library rescan");
	busy = 1;
	finish_on_tick = 1;
	frame(0);
	expect(s_contentStoreWanted && !busy, "a finished install asks for a library rescan");
	finish_on_tick = 0;
	busy = 0;

	/* 11. A track's options. */
	gt.timer += 100;
	s_seedSelected = 1;
	room[1].lev_bytes = 1234567; room[1].vrm_bytes = 262144; /* pinned files: the long text */
	frame(0);
	expect(frame(BTN_SQUARE) == 1 && s_seedTrack == SEED_TRACK_OPTIONS && !back_leaves(), "Square opens the options; Back is held");
	outside = 0;
	frame(BTN_CROSS); /* Required files */
	expect(s_seedTrack == SEED_TRACK_TEXT && strstr(s_seedText, "tracks/t1/original") != NULL, "Required files names the folder");
	frame(0);
	expect(outside == 0, "the text view fits the frame");
	if (outside) printf("  first outside: %s\n", outside_text);
	frame(BTN_DOWN);
	frame(0);
	expect(s_seedTextPage == 1, "Down turns the page of a long text");
	frame(BTN_DOWN); frame(BTN_DOWN); frame(BTN_DOWN); frame(0);
	expect(s_seedTextPage >= 1 && outside == 0, "paging stops at the last page");
	expect(frame(BTN_TRIANGLE) == 1 && s_seedTrack == SEED_TRACK_OPTIONS && !back_leaves(), "Back from a text view returns to the options");
	snprintf(library_entries[0].title, sizeof library_entries[0].title, "%s", room[1].title);
	snprintf(library_entries[0].version, sizeof library_entries[0].version, "%s", "1.0");
	library_entries[0].installed = 1;
	library_entries[0].local.trackID = 77;
	s_contentLibrary.count = 1;
	frame(BTN_DOWN);
	frame(BTN_CROSS); /* Installed copies */
	expect(strstr(s_seedText, "v1.0 installed") != NULL, "Installed copies lists the installed track of that name");
	frame(BTN_TRIANGLE);
	frame(BTN_DOWN);
	frame(BTN_CROSS); /* Open source page */
	expect(!strcmp(opened_url, "https://www.projectsaphi.com/tracks/77") && s_seedTrack == SEED_TRACK_OPTIONS,
	       "Open source page finds the Saphi id by name");
	frame(BTN_DOWN);
	frame(BTN_CROSS); /* Seed identity */
	expect(strstr(s_seedText, "Seed Seed42. Slot Decrypt. Needs 3 custom tracks") != NULL, "Seed identity names seed and slot");
	frame(BTN_TRIANGLE);
	expect(frame(BTN_TRIANGLE) == 1 && s_seedTrack == SEED_TRACK_CLOSED && back_leaves(), "Back closes the options, then leaves");
	frame(BTN_SQUARE);
	gt.timer += 100;
	expect(frame(0) == 1 && s_seedTrack == SEED_TRACK_CLOSED, "a fresh visit closes the options");

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src, exe = Path(tmp) / "seed_page.c", Path(tmp) / "seed_page"
    src.write_text(prelude + layout + layout_end + page + tests, encoding="utf-8")
    subprocess.run(["cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=undefined,address", "-fno-sanitize-recover=all",
                    "-I" + str(root), "-I" + str(root / "include"), str(src), "-o", str(exe)], check=True, cwd=root)
    subprocess.run([str(exe)], check=True, cwd=root)
print("PASS: Seed tab: off without a plan, Back held only by the open install question or track options on its tab, one install per "
      "confirm, self-closing question, selection bounds, fresh visits, L2 rescan, fits the frame, track options and text views")
