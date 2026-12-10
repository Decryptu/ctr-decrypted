/* An installed track's extra options on the Mods screen: its source page,
   its custom_tracks YAML (Copy YAML, Save YAML), and for the release-profile
   package the room or Play Solo uses (AP_CustomContentPackage) Finish setup
   and the Relic times editor. Included by MM_CustomManager.c, which lists
   these rows in a track's options (MM_Mods_ActionRows) and hands the pad to
   the editor while it is open. The work is done by merged platform code:
   Platform_OpenURL, AP_Solo_ExportTrackYaml, CustomTrackManager_*. */

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
#define MODS_TRACK_TOOLS 1
#include "../../ap/ap_hooks.h"
#include "../../ap/ap_solo.h"
#else
#define MODS_TRACK_TOOLS 0
#endif

/* The track's web page: its Project Saphi page, or the source URL its
   package records. Empty when none is known (an imported patch). */
static void MM_Mods_SourceUrl(const struct CustomTrackLibraryEntry *entry, char *url, size_t size)
{
    const int trackID = entry->local.trackID > 0 ? entry->local.trackID : entry->local.permissionTrackID;
    url[0] = 0;
    if (trackID > 0) snprintf(url, size, "https://www.projectsaphi.com/tracks/%d", trackID);
    else if (entry->local.sourceUrl[0]) snprintf(url, size, "%s", entry->local.sourceUrl);
}

#if MODS_TRACK_TOOLS
/* The installed revision is the release-profile package's exact files. */
static int MM_Mods_IsManaged(const struct CustomTrackLibraryEntry *entry)
{
    const struct CustomTrackManagerPackage *p = AP_CustomContentPackage();
    return entry && p && entry->installed && p->packageUuid && p->levSha256 && p->vrmSha256 && p->version &&
           !strcmp(entry->version, p->version) && !strcmp(entry->local.uuid, p->packageUuid) &&
           !strcmp(entry->local.levSha256, p->levSha256) && !strcmp(entry->local.vrmSha256, p->vrmSha256);
}

static int MM_Mods_ManagedReady(void)
{
    const struct CustomTrackManagerStatus *s = AP_CustomContentStatus();
    return s->state == CTR_CT_MANAGER_READY && s->verifiedPackageSha256[0];
}

/* Copy YAML (save 0) or Save YAML (save 1). The release-profile package
   writes its verified profile with its relic times; any other track the
   Play Solo export of its installed files. */
static void MM_Mods_ExportYaml(const struct CustomTrackLibraryEntry *entry, int save, char *message, size_t size)
{
    if (!MM_Mods_IsManaged(entry) || !MM_Mods_ManagedReady())
    {
        AP_Solo_ExportTrackYaml(entry, save, message, size);
        return;
    }
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    struct CustomTrackRelicTimes relic;
    static char yaml[4096];
    CustomTrackManager_LoadRelicTimes(NativeAssets_GetAssetDir(), package, status, &relic);
    if (!save)
    {
        if (CustomTrackManager_RenderYaml(package, status, &relic, yaml, sizeof yaml) && Platform_SetClipboardText(yaml))
            snprintf(message, size, "%s", relic.set ? "YAML copied, with relic times." : "YAML copied. No relic times, so no Relic Race.");
        else snprintf(message, size, "Could not copy the YAML.");
    }
    else
    {
        struct CustomTrackManagerStatus exported;
        if (CustomTrackManager_SaveYaml(NativeAssets_GetAssetDir(), package, status, &relic, &exported))
            snprintf(message, size, "Saved to %.200s", exported.yamlPath);
        else snprintf(message, size, "Could not save the YAML.");
    }
}

/* Finish setup: check the package's files again and write its local
   manifest. Offered while the package is installed but not Ready. */
static int MM_Mods_NeedsSetup(const struct CustomTrackLibraryEntry *entry)
{
    return MM_Mods_IsManaged(entry) && !MM_Mods_ManagedReady();
}

static void MM_Mods_FinishSetup(char *message, size_t size)
{
    AP_CustomContentVerify();
    snprintf(message, size, "%.500s", AP_CustomContentStatus()->detail);
}

/* Relic times: offered on the Ready package when it has relic crates. */
static int MM_Mods_HasRelicTimes(const struct CustomTrackLibraryEntry *entry)
{
    return MM_Mods_IsManaged(entry) && MM_Mods_ManagedReady() && AP_CustomContentPackage()->flagRelicCrates;
}

/* ---- The Relic times editor, in the panel ----
   Three times, MM:SS.CC: Left / Right move between digits and on to Save,
   Cancel and Clear, Up / Down change a digit. Cross on a digit moves to
   Save; Cross on Save stores them; Clear asks a second Cross. Triangle
   leaves without saving. Times typed for one package's files are never
   saved for another's. */
#define MODS_RELIC_DIGITS 6
#define MODS_RELIC_SAVE (3 * MODS_RELIC_DIGITS)
#define MODS_RELIC_CANCEL (MODS_RELIC_SAVE + 1)
#define MODS_RELIC_CLEAR (MODS_RELIC_SAVE + 2)
#define MODS_RELIC_POSITIONS (MODS_RELIC_SAVE + 3)
static int s_relicCentis[3], s_relicPos, s_relicClearArmed;
static char s_relicFor[NATIVE_SHA256_HEX_BYTES];

static int MM_Relic_Digit(int centis, int d)
{
    static const int place[MODS_RELIC_DIGITS] = {60000, 6000, 1000, 100, 10, 1};
    const int minutes = centis / 6000, rest = centis % 6000;
    if (d < 2) return d == 0 ? minutes / 10 : minutes % 10;
    return (rest / place[d]) % (d == 2 ? 6 : 10);
}

static int MM_Relic_Step(int centis, int d, int up)
{
    static const int limit[MODS_RELIC_DIGITS] = {6, 10, 6, 10, 10, 10};
    int digits[MODS_RELIC_DIGITS];
    for (int i = 0; i < MODS_RELIC_DIGITS; i++) digits[i] = MM_Relic_Digit(centis, i);
    digits[d] = (digits[d] + (up ? 1 : limit[d] - 1)) % limit[d];
    return (digits[0] * 10 + digits[1]) * 6000 + (digits[2] * 10 + digits[3]) * 100 + digits[4] * 10 + digits[5];
}

static void MM_Relic_Load(void)
{
    struct CustomTrackRelicTimes relic;
    CustomTrackManager_LoadRelicTimes(NativeAssets_GetAssetDir(), AP_CustomContentPackage(), AP_CustomContentStatus(), &relic);
    for (int t = 0; t < 3; t++) s_relicCentis[t] = relic.set ? CustomTrackManager_RelicCentisFromTicks(relic.ticks[t]) : 0;
}

static void MM_Relic_Open(char *message, size_t size)
{
    snprintf(s_relicFor, sizeof s_relicFor, "%.64s", AP_CustomContentStatus()->verifiedPackageSha256);
    MM_Relic_Load();
    s_relicPos = 0;
    s_relicClearArmed = 0;
    snprintf(message, size, "Left/Right: move. Up/Down: change the digit.");
}

/* Returns 1 when the editor closed. */
static int MM_Relic_Input(int tapped, char *message, size_t size)
{
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    const int pos = s_relicPos;
    if (status->state != CTR_CT_MANAGER_READY || strcmp(status->verifiedPackageSha256, s_relicFor))
    {
        snprintf(message, size, "The package changed. Relic times not saved.");
        return 1;
    }
    if (tapped & (BTN_TRIANGLE | BTN_START))
    {
        OtherFX_Play(2, 1);
        snprintf(message, size, "Relic times not changed.");
        return 1;
    }
    if (tapped & (BTN_LEFT | BTN_RIGHT))
    {
        s_relicPos = (pos + ((tapped & BTN_LEFT) ? MODS_RELIC_POSITIONS - 1 : 1)) % MODS_RELIC_POSITIONS;
        s_relicClearArmed = 0;
        OtherFX_Play(0, 1);
    }
    if ((tapped & (BTN_UP | BTN_DOWN)) && pos < MODS_RELIC_SAVE)
    {
        s_relicCentis[pos / MODS_RELIC_DIGITS] =
            MM_Relic_Step(s_relicCentis[pos / MODS_RELIC_DIGITS], pos % MODS_RELIC_DIGITS, (tapped & BTN_UP) != 0);
        OtherFX_Play(0, 1);
    }
    if (tapped & (BTN_CROSS | BTN_CIRCLE))
    {
        OtherFX_Play(1, 1);
        if (pos < MODS_RELIC_SAVE)
        {
            s_relicPos = MODS_RELIC_SAVE;
            snprintf(message, size, "Cross on Save keeps these times.");
        }
        else if (pos == MODS_RELIC_SAVE)
        {
            int ticks[3];
            for (int t = 0; t < 3; t++) ticks[t] = CustomTrackManager_RelicTicksFromCentis(s_relicCentis[t]);
            if (ticks[0] < 0 || ticks[1] < 0 || ticks[2] < 0)
                snprintf(message, size, "Enter all three times, 0:00.01 or longer.");
            else if (!CustomTrackManager_RelicTimesValid(ticks))
                snprintf(message, size, "Sapphire must be slower than Gold, Gold slower than Platinum.");
            else if (!CustomTrackManager_SaveRelicTimes(NativeAssets_GetAssetDir(), AP_CustomContentPackage(), status, ticks))
                snprintf(message, size, "Could not save the relic times.");
            else
            {
                snprintf(message, size, "Relic times saved. The YAML includes them.");
                return 1;
            }
        }
        else if (pos == MODS_RELIC_CANCEL)
        {
            snprintf(message, size, "Relic times not changed.");
            return 1;
        }
        else if (!s_relicClearArmed)
        {
            s_relicClearArmed = 1;
            snprintf(message, size, "Cross again to clear. The YAML then has no Relic Race.");
        }
        else if (CustomTrackManager_ClearRelicTimes(NativeAssets_GetAssetDir(), AP_CustomContentPackage()))
        {
            snprintf(message, size, "Relic times cleared. The YAML has no Relic Race.");
            return 1;
        }
        else snprintf(message, size, "Could not clear the relic times.");
    }
    return 0;
}

static void MM_Relic_Draw(const char *message, uint32_t *ot)
{
    static const char *const tiers[3] = {"Sapphire", "Gold", "Platinum"};
    static const char *const buttons[3] = {"Save", "Cancel", "Clear"};
    char text[24];
    MM_CustomText_Draw("Relic times", MODS_PANEL_X, 70, MODS_PANEL_W, 1, ORANGE, ot);
    for (int t = 0; t < 3; t++)
    {
        const int y = 84 + t * 12, c = s_relicCentis[t];
        const int rowSel = s_relicPos < MODS_RELIC_SAVE && s_relicPos / MODS_RELIC_DIGITS == t;
        snprintf(text, sizeof text, "%d%d:%d%d.%d%d", MM_Relic_Digit(c, 0), MM_Relic_Digit(c, 1), MM_Relic_Digit(c, 2),
                 MM_Relic_Digit(c, 3), MM_Relic_Digit(c, 4), MM_Relic_Digit(c, 5));
        DecalFont_DrawLineOT((char *)tiers[t], MODS_PANEL_X, y, FONT_SMALL, rowSel ? ORANGE : WHITE, ot);
        DecalFont_DrawLineOT(text, MODS_PANEL_X + 120, y, FONT_SMALL, WHITE, ot);
        if (rowSel)
        {
            static const int column[MODS_RELIC_DIGITS] = {0, 1, 3, 4, 6, 7};
            const int d = column[s_relicPos % MODS_RELIC_DIGITS];
            RECT sel = {MODS_PANEL_X + 120 + DecalFont_GetLineWidthStrlen(text, d, FONT_SMALL) - 1, y - 1,
                        DecalFont_GetLineWidthStrlen(text + d, 1, FONT_SMALL) + 2, 12};
            CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot, &GAME_TRACKER->backBuffer->primMem);
        }
    }
    for (int b = 0; b < 3; b++)
    {
        const int sel = s_relicPos == MODS_RELIC_SAVE + b;
        DecalFont_DrawLineOT((char *)buttons[b], MODS_PANEL_X + b * 80, 124, FONT_SMALL, sel ? ORANGE : WHITE, ot);
    }
    if (message && message[0]) MM_CustomText_Draw(message, MODS_PANEL_X, 136, MODS_PANEL_W, 2, WHITE, ot);
    MM_CustomText_Draw(NativeMenu_Labels("* OK  ^ Back"), MODS_PANEL_X, MODS_PANEL_PROMPT_Y, MODS_PANEL_W, 1, ORANGE, ot);
}
#endif
