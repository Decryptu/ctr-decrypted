/* The Seed tab of the Mods screen, in a content-plan room. Included by
   MM_CustomManager.c in the AP player client, which draws the title and the
   tabs and calls MM_CurrentSeed_Page for the tab's body.

   Laid out like the other tabs: the room's custom tracks in the list, tagged
   READY, MISSING or CHECK; the panel shows the selected one (the panel every
   tab shares, MM_Mods_DrawPanelHead): its author, size and where it comes
   from, and what to do about it. The footer's message line names the slot
   and how many tracks are ready. Cross asks to install what is missing
   (count, size), in the panel; Cross there installs, Triangle cancels. L2
   rescans, as it refreshes on every tab. A track installed from Tracks counts
   as Ready (CustomTrackManager_LocateContentFiles also looks in the package
   store). Square opens the selected track's options in the panel: Required
   files (what the seed pins and where it goes), Installed copies (installed
   tracks of that name), Open source page, and Seed identity (room or Play
   Solo seed, slot, tracks ready). A text view turns pages with Up / Down;
   Triangle goes back. Rooms without a content plan, or whose plan names no custom
   content, have no Seed tab. Decisions and text live in
   ap/ap_seed_content_logic.h; the install in ap/ap_hooks_seed_content.c. */

#include "../../ap/ap_net.h" /* ap_net_slot_name: the footer's slot line */

static int s_seedSelected;
static int s_seedOverview;     /* the Install missing question is open */
/* Square: the track's options, then one text view. */
enum { SEED_TRACK_CLOSED, SEED_TRACK_OPTIONS, SEED_TRACK_TEXT };
enum { SEED_OPTION_FILES, SEED_OPTION_COPIES, SEED_OPTION_SOURCE, SEED_OPTION_IDENTITY, SEED_OPTION_COUNT };
static int s_seedTrack, s_seedOption, s_seedTextPage;
static char s_seedTextTitle[AP_SEED_TEXT_MAX], s_seedText[1024];
static unsigned int s_seedLastFrame;
static char s_seedMessage[256];

/* Back closes the install question or a track's options first instead of
   leaving the Mods screen. */
static int MM_CurrentSeed_ConsumesBack(int section)
{
	return section == s_customContentSection && (s_seedOverview || s_seedTrack != SEED_TRACK_CLOSED) && s_modsSeed &&
	       AP_SeedContentActive();
}

/* The Saphi page of a seed track: its own id, else an installed or catalogue
   track of the same name. 0 when none is known. */
static int MM_Seed_SourceTrack(const struct AP_SeedContentRow *r)
{
	int trackID = r->saphi_track_id;
	for (size_t i = 0; i < s_contentLibrary.count && trackID <= 0; i++)
		if (!strcmp(s_contentLibrary.entries[i].title, r->title)) trackID = s_contentLibrary.entries[i].local.trackID;
	for (size_t i = 0; i < CustomSaphi_Count(s_saphiCatalogue) && trackID <= 0; i++)
		if (!strcmp(CustomSaphi_Row(s_saphiCatalogue, i)->title, r->title)) trackID = CustomSaphi_Row(s_saphiCatalogue, i)->trackID;
	return trackID > 0 ? trackID : 0;
}

static void MM_Seed_RequiredFiles(const struct AP_SeedContentRow *r, char *text, size_t size)
{
	char lev[24], vrm[24], instruction[256], locator[160], folder[AP_SEED_ID_MAX];
	ap_seed_format_bytes(r->lev_bytes, lev, sizeof lev);
	ap_seed_format_bytes(r->vrm_bytes, vrm, sizeof vrm);
	ap_seed_instruction(r, instruction, sizeof instruction);
	ap_seed_locator_line(r, locator, sizeof locator);
	ap_seed_plain_text(r->folder, folder, sizeof folder);
	if (r->source == AP_SEED_SOURCE_BUNDLED)
		snprintf(text, size, "Comes with the game in tracks/%s. %s", folder, instruction);
	else if (r->lev_bytes || r->vrm_bytes)
		snprintf(text, size, "Version %s. LEV %s and VRM %s with the exact hashes the seed pins. "
		         "Files added by hand go in tracks/%s/original. %s. %s", r->revision, lev, vrm, folder, locator, instruction);
	else
		snprintf(text, size, "Version %s. The original LEV and VRM go in tracks/%s/original. %s", r->revision, folder, instruction);
}

/* Installed tracks with the seed track's name: an explanation, never a Ready
   claim (the seed's pins decide). */
static void MM_Seed_Copies(const struct AP_SeedContentRow *r, char *out, size_t size)
{
	size_t used = 0;
	int found = 0;
	out[0] = 0;
	for (size_t i = 0; i < s_contentLibrary.count && used + 1 < size; i++)
	{
		const struct CustomTrackLibraryEntry *e = &s_contentLibrary.entries[i];
		if ((!e->installed && !e->scanFailed) || !MM_CustomSearchMatch(e->title, r->title) || strlen(e->title) != strlen(r->title))
			continue;
		used += (size_t)snprintf(out + used, size - used, "%sv%.24s %s%s", found ? ". " : "", e->version,
		                         e->installed ? (e->local.xdelta ? "imported" : "installed") : "failed checks",
		                         e->installed && !strcmp(e->version, r->revision) ? ", the seed's version" : "");
		found++;
	}
	if (!found) snprintf(out, size, "No installed track with this name.");
	else if (used + 1 < size) snprintf(out + used, size - used, ". The seed checks the exact files, not the name.");
}

static void MM_Seed_Identity(int count, int ready, char *text, size_t size)
{
	char seed[96] = "", slot[64] = "";
	ap_net_seed_name(seed, sizeof seed);
	ap_net_slot_name(slot, sizeof slot);
	snprintf(text, size, "%s. Seed %s. Slot %s. Needs %d custom track%s, %d ready.",
	         AP_Solo_SessionActive() ? "Play Solo seed" : "Connected room", seed[0] ? seed : "unknown",
	         slot[0] ? slot : "unknown", count, count == 1 ? "" : "s", ready);
}

/* Wrap text to the panel's width and draw one page of `lines` lines; returns
   the page count. */
static int MM_Seed_DrawPage(const char *text, int page, int y, int lines, uint32_t *ot)
{
	char plain[1024], line[128];
	const char *p = plain;
	int drawn = 0, total = 0;
	ap_seed_plain_text(text, plain, sizeof plain);
	while (*p)
	{
		size_t n = 0, cut = 0;
		while (*p == ' ') p++;
		if (!*p) break;
		while (p[n] && n + 1 < sizeof line)
		{
			line[n] = p[n];
			line[n + 1] = 0;
			if (DecalFont_GetLineWidth(line, FONT_SMALL) > MODS_PANEL_W) break;
			if (p[n] == ' ') cut = n;
			n++;
		}
		if (p[n] && cut) n = cut;
		if (!n) n = 1;
		line[n] = 0;
		p += n;
		if (total / lines == page && drawn < lines)
			DecalFont_DrawLineOT(line, MODS_PANEL_X, y + 12 * drawn++, FONT_SMALL, WHITE, ot);
		total++;
	}
	return total ? (total + lines - 1) / lines : 1;
}

/* Square's options for the selected track, and the text view they open. */
static int MM_Seed_TrackInput(int tapped, const struct AP_SeedContentRow *r, int count, int ready)
{
	if (s_seedTrack == SEED_TRACK_CLOSED || !r)
	{
		s_seedTrack = SEED_TRACK_CLOSED;
		return tapped;
	}
	if (tapped & (BTN_TRIANGLE | BTN_START))
	{
		s_seedTrack = s_seedTrack == SEED_TRACK_TEXT ? SEED_TRACK_OPTIONS : SEED_TRACK_CLOSED;
		OtherFX_Play(2, 1);
	}
	else if (s_seedTrack == SEED_TRACK_TEXT)
	{
		if (tapped & (BTN_UP | BTN_DOWN))
		{
			s_seedTextPage += (tapped & BTN_UP) ? -1 : 1;
			OtherFX_Play(0, 1);
		}
	}
	else if (tapped & (BTN_UP | BTN_DOWN))
	{
		s_seedOption = (s_seedOption + ((tapped & BTN_UP) ? SEED_OPTION_COUNT - 1 : 1)) % SEED_OPTION_COUNT;
		OtherFX_Play(0, 1);
	}
	else if (tapped & (BTN_CROSS | BTN_CIRCLE))
	{
		OtherFX_Play(1, 1);
		s_seedTextPage = 0;
		snprintf(s_seedTextTitle, sizeof s_seedTextTitle, "%s", r->title);
		switch (s_seedOption)
		{
		case SEED_OPTION_FILES: MM_Seed_RequiredFiles(r, s_seedText, sizeof s_seedText); break;
		case SEED_OPTION_COPIES: MM_Seed_Copies(r, s_seedText, sizeof s_seedText); break;
		case SEED_OPTION_IDENTITY:
			snprintf(s_seedTextTitle, sizeof s_seedTextTitle, "Seed identity");
			MM_Seed_Identity(count, ready, s_seedText, sizeof s_seedText);
			break;
		default:
		{
			const int trackID = MM_Seed_SourceTrack(r);
			char url[96];
			snprintf(url, sizeof url, "https://www.projectsaphi.com/tracks/%d", trackID);
			snprintf(s_seedMessage, sizeof s_seedMessage, "%s",
			         r->source == AP_SEED_SOURCE_BUNDLED ? "Comes with the game. No source page." :
			         !trackID ? "No source page is known for this track." :
			         Platform_OpenURL(url) ? "Opened the source page." : "Could not open the source page.");
			return 0;
		}
		}
		s_seedTrack = SEED_TRACK_TEXT;
	}
	return 0;
}

static void MM_Seed_DrawTrack(uint32_t *ot)
{
	static const char *const labels[SEED_OPTION_COUNT] = {"Required files", "Installed copies", "Open source page", "Seed identity"};
	if (s_seedTrack == SEED_TRACK_TEXT)
	{
		char page[32];
		int pages;
		MM_CustomText_Draw(s_seedTextTitle, MODS_PANEL_X, 70, MODS_PANEL_W, 1, ORANGE, ot);
		pages = MM_Seed_DrawPage(s_seedText, 0 > s_seedTextPage ? 0 : s_seedTextPage, 84, 6, ot);
		if (s_seedTextPage < 0) s_seedTextPage = 0;
		if (s_seedTextPage >= pages) s_seedTextPage = pages - 1;
		snprintf(page, sizeof page, pages > 1 ? "%d/%d  ^ Back" : "^ Back", s_seedTextPage + 1, pages);
		MM_CustomText_Draw(NativeMenu_Labels(page), MODS_PANEL_X, MODS_PANEL_PROMPT_Y, MODS_PANEL_W, 1, ORANGE, ot);
		return;
	}
	for (int i = 0; i < SEED_OPTION_COUNT; i++)
	{
		RECT box = {MODS_PANEL_X - 4, MODS_PANEL_INFO_Y - 12 + i * 12, MODS_PANEL_W + 6, 12};
		MM_CustomText_Draw(labels[i], MODS_PANEL_X, box.y + 1, MODS_PANEL_W, 1, i == s_seedOption ? ORANGE : WHITE, ot);
		if (i == s_seedOption) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot, &sdata->gGT->backBuffer->primMem);
	}
	MM_CustomText_Draw(NativeMenu_Labels("* OK  ^ Close"), MODS_PANEL_X, MODS_PANEL_PROMPT_Y, MODS_PANEL_W, 1, ORANGE, ot);
}

static const char *MM_Seed_Tag(int state)
{
	return state == AP_SEED_STATE_READY ? "READY" : state == AP_SEED_STATE_MISSING ? "MISSING" : "CHECK";
}

/* The Seed tab's body, below the Mods screen's title and tabs. */
static void MM_CurrentSeed_Page(uint32_t *ot, struct GamepadBuffer *pad)
{
	struct AP_SeedContentRow rows[AP_SEED_ROWS_MAX];
	const unsigned int now = (unsigned int)sdata->gGT->timer;
	int tapped = pad->buttonsTapped, count, ready, i, first;
	char line[256], size[24], slot[64] = "";

	if (!AP_SeedContentActive())
	{
		s_seedOverview = 0;
		return;
	}
	/* A fresh visit starts clean; a running install keeps its message. */
	if (now - s_seedLastFrame > 2 && !AP_SeedContentInstallBusy())
	{
		s_seedMessage[0] = '\0';
		s_seedOverview = 0;
		s_seedTrack = SEED_TRACK_CLOSED;
	}
	s_seedLastFrame = now;
	{
		/* A finished install added packages: rescan the library for Installed. */
		const int wasInstalling = AP_SeedContentInstallBusy();
		AP_SeedContentInstallTick(s_seedMessage, sizeof s_seedMessage);
		if (wasInstalling && !AP_SeedContentInstallBusy()) s_contentStoreWanted = 1;
	}

	count = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	ready = ap_seed_ready_count(rows, count);
	if (s_seedSelected >= count) s_seedSelected = count ? count - 1 : 0;

	if (s_seedOverview)
	{
		if (tapped & (BTN_TRIANGLE | BTN_START))
		{
			s_seedOverview = 0;
			OtherFX_Play(2, 1);
		}
		else if (tapped & (BTN_CROSS | BTN_CIRCLE))
		{
			s_seedOverview = 0;
			OtherFX_Play(1, 1);
			AP_SeedContentInstallStart(s_seedMessage, sizeof s_seedMessage);
		}
		tapped = 0;
	}
	tapped = MM_Seed_TrackInput(tapped, count ? &rows[s_seedSelected] : NULL, count, ready);
	if (count && (tapped & BTN_SQUARE))
	{
		s_seedTrack = SEED_TRACK_OPTIONS;
		s_seedOption = SEED_OPTION_FILES;
		s_seedMessage[0] = '\0';
		OtherFX_Play(1, 1);
		tapped = 0;
	}
	if (count && (tapped & (BTN_UP | BTN_DOWN)))
	{
		s_seedSelected = (s_seedSelected + ((tapped & BTN_UP) ? count - 1 : 1)) % count;
		OtherFX_Play(0, 1);
	}
	if (tapped & BTN_L2)
	{
		if (AP_SeedContentInstallBusy())
			snprintf(s_seedMessage, sizeof s_seedMessage, "Wait for the install to finish, then refresh.");
		else
		{
			AP_CustomContentRescan();
			count = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
			ready = ap_seed_ready_count(rows, count);
			snprintf(s_seedMessage, sizeof s_seedMessage, "Rescanned. Ready: %d / %d.", ready, count);
		}
	}
	if (tapped & (BTN_CROSS | BTN_CIRCLE))
	{
		int plan[AP_SEED_ROWS_MAX], queued = 0;
		uint64_t bytes = 0;
		OtherFX_Play(1, 1);
		if (AP_SeedContentInstallPreview(plan, &queued, &bytes, s_seedMessage, sizeof s_seedMessage) == AP_SEED_PLAN_OK)
		{
			s_seedOverview = 1;
			s_seedMessage[0] = '\0';
		}
	}

	first = (s_seedSelected / 7) * 7;
	for (i = first; i < first + 7 && i < count; i++)
	{
		RECT box = MM_Mods_RowBox(i - first);
		const int state = ap_seed_row_state(&rows[i]);
		MM_CustomText_Draw(rows[i].title, 32, box.y + 2, MODS_LIST_TEXT_W - 64, 1, i == s_seedSelected ? ORANGE : WHITE, ot);
		MM_CustomText_Draw(MM_Seed_Tag(state), MODS_LIST_RIGHT, box.y + 2, 80, 1,
		                   JUSTIFY_RIGHT | (state == AP_SEED_STATE_READY ? GRAY : RED), ot);
		if (i == s_seedSelected)
			CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot, &sdata->gGT->backBuffer->primMem);
	}
	MM_Mods_DrawScrollBar(count, first, ot);

	if (count)
	{
		const struct AP_SeedContentRow *r = &rows[s_seedSelected];
		char instruction[256];
		const int bundled = r->source == AP_SEED_SOURCE_BUNDLED;
		if (s_seedTrack == SEED_TRACK_TEXT) MM_Seed_DrawTrack(ot);
		else MM_Mods_DrawPanelHead(MODS_PANEL_X, r->title, r->revision, bundled || s_seedTrack ? "" : r->author, ot);
		if (s_seedTrack == SEED_TRACK_OPTIONS) MM_Seed_DrawTrack(ot);
		else if (s_seedTrack == SEED_TRACK_TEXT) {}
		else if (s_seedOverview)
		{
			int plan[AP_SEED_ROWS_MAX], queued = 0;
			uint64_t bytes = 0;
			char reason[160];
			if (AP_SeedContentInstallPreview(plan, &queued, &bytes, reason, sizeof reason) != AP_SEED_PLAN_OK)
			{
				/* Something changed while the question was open: show why and close. */
				snprintf(s_seedMessage, sizeof s_seedMessage, "%s", reason);
				s_seedOverview = 0;
			}
			else
			{
				ap_seed_format_bytes(bytes, size, sizeof size);
				snprintf(line, sizeof line, "Download %d track%s (%s) from Project Saphi?", queued, queued == 1 ? "" : "s", size);
				MM_CustomText_Draw(line, MODS_PANEL_X, MODS_PANEL_INFO_Y, MODS_PANEL_W, 3, WHITE, ot);
				MM_CustomText_Draw(NativeMenu_Labels("* Install  ^ Cancel"), MODS_PANEL_X, MODS_PANEL_PROMPT_Y, MODS_PANEL_W, 1, ORANGE, ot);
			}
		}
		if (!s_seedOverview && s_seedTrack == SEED_TRACK_CLOSED)
		{
			if (bundled) snprintf(line, sizeof line, "Included");
			else
			{
				ap_seed_format_bytes((uint64_t)r->lev_bytes + r->vrm_bytes, size, sizeof size);
				snprintf(line, sizeof line, "%s, %s", size, r->source == AP_SEED_SOURCE_SAPHI ? "Project Saphi" : "by hand");
			}
			if (bundled && ap_seed_row_state(r) == AP_SEED_STATE_READY) snprintf(instruction, sizeof instruction, "Files verified");
			else ap_seed_instruction(r, instruction, sizeof instruction);
			MM_Mods_DrawPanelBody(line, instruction, ready < count ? (AP_SeedContentInstallBusy() ? "Installing..." : "* Install  [ Options") : "[ Options", ot);
		}
	}

	/* The footer's message line: a message, or the slot and what is ready. */
	ap_net_slot_name(slot, sizeof slot);
	snprintf(line, sizeof line, "%s%s%d / %d tracks ready", slot, slot[0] ? ": " : "", ready, count);
	MM_Mods_DrawFooter(s_seedMessage[0] ? s_seedMessage : line, NULL, 1, (size_t)s_seedSelected, (size_t)count, NULL, ot);
	MM_Mods_DrawBoxes(ot);
}
