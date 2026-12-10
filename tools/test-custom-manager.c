// cc -m32 -ffunction-sections -fdata-sections -Wl,--gc-sections -DCTR_NATIVE -DCTR_AP -DCTR_AP_AUTHORING -DCTR_CUSTOM_TRACKS -DCTR_CUSTOM_PACKAGES -DBUILD=926 -I include -I . tools/test-custom-manager.c -o /tmp/test-custom-manager
/* Production manager input and font-bound checks; workers/rendering are stubbed. */
#include <stdio.h>
#include "menu-label-stub.h"
#include <string.h>
#include <common.h>
#include <platform/native_input.h>
#include <platform/native_assets.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_saphi_catalogue.h>
#include "../ap/ap_solo.h"
struct sData sdata_static;
struct Data data;
#define DecalFont_DrawLineOT UnusedDraw
#include "../game/DecalFont.c"
#undef DecalFont_DrawLineOT
#include "../game/230/MM_CustomText.c"
#define CONN_PAD_COMMIT (RAW_BTN_CROSS | RAW_BTN_CIRCLE)
#define CONN_PAD_CANCEL (RAW_BTN_TRIANGLE | RAW_BTN_START)
static struct CustomTrackLibrary s_contentLibrary;
static int s_contentLibraryLoaded, s_contentLibraryTab, s_contentSearchEditing, s_contentSearchPadPrev, s_contentStoreWanted;
static int s_modsSeed, s_modsFromTitle, s_modsRacers;
static unsigned int s_contentStoreGeneration;
/* MM_ConfigMenu.c and 230.c, around the manager in the game. */
void MM_Mods_OpenFromTitle(void) { s_modsFromTitle=1; }
static Color neutralColor;
#define MM_CHARACTER_SELECT_NEUTRAL_COLOR neutralColor
static int removes;
int CustomPackage_RemoveInstalled(const char *a,const char *pin,char *e,size_t n)
{ (void)a;(void)pin;(void)e;(void)n;removes++;return 1; }
int CustomPackage_IsBuiltin(const char *uuid) { return uuid && !strcmp(uuid,"builtin-uuid"); }
static char s_contentSearchBackup[81], s_contentInstallPin[65];
static struct CustomSaphiCatalogue *s_saphiCatalogue;
static int s_saphiRefreshBusy, s_saphiLoaded, s_saphiDownloading;
static char s_saphiMessage[512], s_saphiQuery[81];
static size_t s_saphiSelection[2];
static int checks, failures, refreshResult, installResult, starts, textResult;
static int musicStarts, musicResult = -1;
static int publishOK=1, publishCalls;
static struct CustomSaphiRevision rows[9];
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n",__LINE__,#x); } } while (0)
static void MM_CustomLibrary_Tick(int reload) { (void)reload; }
static int MM_CustomLibrary_Busy(void) { return s_saphiDownloading; }
int Platform_InputRawGamepadButtons(void) { return 0; }
int NativeText_Result(void) { return textResult; }
void NativeText_Resolve(int result) { textResult=result; }
void NativeText_End(void) { textResult=0; }
int NativeText_Cursor(void) { return 0; }
void NativeText_MoveCursor(int dir) { (void)dir; }
void NativeText_EnableCursor(void) { }
void NativeText_Begin(char *b,int c,int x,int y,int w,int h,int p)
{ (void)b;(void)c;(void)x;(void)y;(void)w;(void)h;(void)p; }
const char *NativeAssets_GetAssetDir(void) { return "/test"; }
const char *NativeAssets_GetBaseDir(void) { return "/test"; }
void XdeltaImport_SetSoloRoot(const char *dir) { (void)dir; }
int XdeltaImport_ReplacedCount(void) { return 0; }
int XdeltaImport_ReplacedCopy(int i,char a[65],char b[65],char c[37],char d[65],char e[65]) { (void)i;(void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
int XdeltaImport_KeptOldCopies(void) { return 0; }
int OtherFX_Play(u32 a,int b) { (void)a;(void)b;return 0; }
int CustomSaphi_StartRefresh(const char *assets) { (void)assets; return 1; }
int CustomSaphi_PollRefresh(struct CustomSaphiCatalogue **out,char *error,size_t n)
{ if(refreshResult==1)*out=(void*)2; if(refreshResult==-2)snprintf(error,n,"Offline"); return refreshResult; }
void CustomSaphi_Free(struct CustomSaphiCatalogue **p) { *p=NULL; }
size_t CustomSaphi_Count(const struct CustomSaphiCatalogue *p) { return p ? 9:0; }
const struct CustomSaphiRevision *CustomSaphi_Row(const struct CustomSaphiCatalogue *p,size_t i)
{ (void)p;return &rows[i]; }
int CustomSaphi_StartInstall(const struct CustomSaphiRevision *r,const struct CustomSaphiRevision *companion,const char *a,const char *pin)
{ (void)r;(void)companion;(void)a;(void)pin;starts++;return 1; }
const struct CustomSaphiRevision *CustomSaphi_FindRelicCompanion(const struct CustomSaphiCatalogue *c,const struct CustomSaphiRevision *r)
{ (void)c;(void)r;return NULL; }
int CustomSaphi_StartMusicRepair(const struct CustomSaphiCatalogue *c,const char *a)
{ (void)c;(void)a;musicStarts++;musicResult=0;return 1; }
int CustomSaphi_PollMusicRepair(int *repaired)
{ int s=musicResult;if(s==1){*repaired=1;musicResult=-1;}return s; }
int CustomSaphi_PollInstall(char pin[65],char *e,size_t n)
{ if(installResult==1){strcpy(pin,"fixture");if(e&&n)e[0]=0;}return installResult; }
int AP_Solo_PublishInstalledStore(const char *pin,char *error,size_t n)
{ (void)pin;publishCalls++;if(!publishOK)snprintf(error,n,"Index unavailable");return publishOK; }
static char drawn[4096];
void DecalFont_DrawLineOT(char *s,s16 x,s16 y,s16 f,s16 flags,u32 *ot)
{ (void)ot; int w=DecalFont_GetLineWidth(s,f);if(flags&JUSTIFY_CENTER)x-=w/2;CHECK(x>=0&&x+w<=512&&y>=0&&y+8<=216);
  if(strlen(drawn)+strlen(s)+2<sizeof drawn){strcat(drawn,s);strcat(drawn,"\n");} }
void RECTMENU_DrawInnerRect(RECT *r,s16 x,u32 *ot)
{ (void)x;(void)ot;CHECK(r->x>=0&&r->x+r->w<=512&&r->y+r->h<=216); }
void CTR_Box_DrawClearBox(const RECT *r,const Color *c,s32 t,u32 *ot,struct PrimMem *primMem)
{ (void)c;(void)t;(void)ot;(void)primMem;CHECK(r->x+r->w<=512); }
/* xdelta import view (0.3.0): worker, dialog and disc are stubbed. */
#include <platform/native_xdelta_import.h>
static int pickState=-1, scanState=-1, installState=-1, scanStarts, installStarts, discards, folderCount;
static struct XdeltaImportSummary fakeSummary;
static unsigned char lastSelected[CTR_XDELTA_ITEM_MAX];
int XdeltaImport_ListFolder(const char *a,char names[][CTR_XDELTA_NAME_MAX],int max)
{ (void)a; for(int i=0;i<folderCount&&i<max;i++) snprintf(names[i],CTR_XDELTA_NAME_MAX,"Pack %d.xdelta",i); return folderCount<max?folderCount:max; }
const char *NativeDiscImage_GetPath(void) { return "/disc.bin"; }
int XdeltaPick_Start(void) { pickState=0; return 1; }
static int abandons;
void XdeltaPick_Abandon(void) { abandons++; pickState=-1; }
int XdeltaPick_Poll(char *path,size_t size) { int s=pickState; if(s==1) snprintf(path,size,"/patches/Pack.xdelta"); if(s==1||s==2) pickState=-1; return s; }
int XdeltaImport_StartScan(const char *p,const char *d,const char *a) { (void)p;(void)d;(void)a; scanStarts++; scanState=0; return 1; }
int XdeltaImport_PollScan(int *progress,struct XdeltaImportSummary *s,char *e,size_t n)
{ *progress=37; if(scanState==1) *s=fakeSummary; if(scanState==-2) snprintf(e,n,"Patch does not match this disc"); return scanState; }
void XdeltaImport_DiscardScan(void) { discards++; scanState=-1; }
int XdeltaImport_StartPatchStates(const char *a,char names[][CTR_XDELTA_NAME_MAX],int count) { (void)a;(void)names;(void)count; return 1; }
int XdeltaImport_PollPatchStates(struct XdeltaPatchState *out,int max) { memset(out,0,sizeof(*out)*(size_t)max); return 1; }
int XdeltaImport_SetItemTitle(unsigned item,const char *title) { (void)item;(void)title; return 1; }
static int lastWhere, dropState;
int XdeltaImport_StartInstall(const unsigned char *sel,unsigned count,const char *a,int where)
{ (void)a; memcpy(lastSelected,sel,count); lastWhere=where; installStarts++; installState=0; return 1; }
int XdeltaPick_TakeDrop(char *path,size_t size) { int s=dropState; if(s==1) snprintf(path,size,"/drop/LRG2.xdelta"); dropState=0; return s; }
int XdeltaImport_PollInstall(int *installed,char *e,size_t n) { (void)e;(void)n; int s=installState; if(s==1){*installed=2;installState=-1;} return s; }
/* Racers tab and track pictures: the catalogue, the library and VRAM are stubbed. */
#include <platform/native_racer_library.h>
#include <platform/native_track_picture.h>
static int pictureStarts;
static int racerInstalledStub, previewStarts;
int NativeRacerLibrary_Scan(const char *d,struct NativeRacerEntry *o,int m)
{ (void)d; if(!racerInstalledStub||m<1) return 0; memset(o,0,sizeof *o); strcpy(o->id,"r1"); strcpy(o->name,"Test Racer"); strcpy(o->authors,"Someone"); strcpy(o->folder,"test-racer"); return 1; }
int NativeRacerLibrary_Remove(const char *d,const char *f,char *e,size_t n) { (void)d;(void)f;(void)e;(void)n; return 1; }
int NativeRacerCatalogue_StartRefresh(void) { return 0; }
int NativeRacerCatalogue_PollRefresh(struct NativeRacerCatalogueEntry *o,int m,int *c,char *e,size_t n) { (void)o;(void)m;(void)c;(void)e;(void)n; return -1; }
int NativeRacerCatalogue_StartInstall(const struct NativeRacerCatalogueEntry *x,const char *d) { (void)x;(void)d; return 0; }
int NativeRacerCatalogue_PollInstall(char *e,size_t n) { (void)e;(void)n; return -1; }
int NativeRacerCatalogue_StartPreview(const struct NativeRacerCatalogueEntry *x,const char *d) { (void)x;(void)d; previewStarts++; return 0; }
int NativeRacerCatalogue_PollPreview(char id[37],unsigned char p[NATIVE_RACER_PORTRAIT_BYTES]) { (void)id;(void)p; return -1; }
int NativeRacers_Count(void) { return 0; }
const char *NativeRacers_Name(int r) { (void)r; return NULL; }
int NativeRacers_Template(int r) { (void)r; return 0; }
struct Icon *NativeRacers_Portrait(int r) { (void)r; return NULL; }
void NativeRacers_Reload(void) {}
static struct Icon pictureIcon;
struct Icon *NativeRacers_TrackPicture(const unsigned short *t,int w,int h) { (void)t;(void)w;(void)h; return &pictureIcon; }
int NativeTrackPicture_Start(int id,int media,const char *path,const char *dir) { (void)id;(void)media;(void)path;(void)dir; pictureStarts++; return 1; }
int NativeTrackPicture_StartCatalogue(int id,const char *path,unsigned int bytes,uint32_t crc,const char *dir) { (void)id;(void)path;(void)bytes;(void)crc;(void)dir; pictureStarts++; return 1; }
int NativeTrackPicture_Poll(int *id,uint16_t out[NATIVE_TRACK_PICTURE_TEXELS]) { (void)id;(void)out; return -2; }
void DecalHUD_DrawPolyGT4(struct Icon *i,s32 x,s32 y,struct PrimMem *p,u32 *ot,Color a,Color b,Color c,Color d,u8 t,s16 s)
{ (void)i;(void)x;(void)y;(void)p;(void)ot;(void)a;(void)b;(void)c;(void)d;(void)t;(void)s; }
void RECTMENU_DrawPolyGT4(struct Icon *i,s32 x,s32 y,struct PrimMem *p,u32 *ot,Color a,Color b,Color c,Color d,u8 t,s16 s)
{ (void)i;(void)p;(void)ot;(void)a;(void)b;(void)c;(void)d;(void)t;(void)s;CHECK(x>=0&&x+NATIVE_TRACK_PICTURE_WIDTH<=512&&y+NATIVE_TRACK_PICTURE_HEIGHT<=216); }
static int saphiBusy;
int ap_custom_track_download_busy(char *text, int size)
{ if (text && size > 0) snprintf(text, size, "%s", saphiBusy ? "Project Saphi is busy, waiting 60s" : ""); return saphiBusy; }
#include "../include/ctr_menu_scrollbar.h"
/* The scroll bar (A4-36): the real thumb geometry, drawn through the highlight stub above so its bounds checks apply. */
static int scrollBars;
void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot)
{
	int ty, th;
	if (!CTR_ScrollBarThumb(total, visible, top, h, 8, &ty, &th))
		return;
	scrollBars++;
	RECT track = {x, y, 4, h}, thumb = {x, y + ty, 4, th};
	CTR_Box_DrawClearBox(&track, NULL, 0, ot, NULL);
	CTR_Box_DrawClearBox(&thumb, NULL, 0, ot, NULL);
}
/* Saphi permission list (A4-74): the resolver itself is tested in
   ap/ap_track_consent.cpp (tools/test-track-consent.cpp); here one Saphi
   track id is refused and the list can be missing. */
#include "../ap/ap_track_consent.h"
static int permDenied=-1, permListed=1, consentRefreshes, permState=AP_TRACK_CONSENT_DONE;
int ap_track_consent_status(int *source,char *detail,int n)
{ if(source)*source=AP_TRACK_CONSENT_SOURCE_LIVE; if(detail&&n>0)detail[0]=0; return permState; }
int ap_track_permission(int track,int author,int saphi,const char *key)
{ (void)author;(void)saphi;(void)key; return !permListed ? AP_TRACK_PERMISSION_UNKNOWN : track==permDenied ? AP_TRACK_PERMISSION_DENY : AP_TRACK_PERMISSION_ALLOW; }
const char *ap_track_permission_text(void)
{ return permListed ? "The author has not allowed in-game download." : "Permission list not loaded, so download is off."; }
int ap_track_consent_refresh_assets(const char *a) { (void)a; consentRefreshes++; return 1; }
/* The selected row's marquee (text_box.c) draws here as the fitted line, so
   the frame checks above still apply; Open source page records its URL. */
static int marqueeResets;
void DecalFont_ResetLineBox(int slot) { (void)slot; marqueeResets++; }
void DecalFont_DrawLineBox(const char *text,int x,int y,int width,short font,int flags,int mode,int slot,unsigned int *ot)
{ (void)font;(void)mode;(void)slot; MM_CustomText_Draw(text,x,y,width,1,flags,ot); }
static char openedUrl[160];
int Platform_OpenURL(const char *url) { snprintf(openedUrl,sizeof openedUrl,"%s",url); return 1; }
#include "../platform/native_mods_off.c"
#include "../game/230/MM_CustomManager.c"
static void tick(int buttons) { struct GamepadBuffer pad={0};pad.buttonsTapped=buttons;drawn[0]=0;MM_CustomManager_Poll();MM_ConfigProc_CustomContent(NULL,NULL,&pad); }
int main(void)
{
 static struct GameTracker gt; static struct DB db;
 gt.backBuffer=&db;sdata->gGT=&gt;
 data.font_charPixWidth[FONT_SMALL]=13;data.font_charPixWidth[FONT_BIG]=17;
 data.font_puncPixWidth[FONT_SMALL]=7;data.font_puncPixWidth[FONT_BIG]=11;
 data.font_buttonPixWidth[FONT_SMALL]=2;data.font_buttonPixWidth[FONT_BIG]=16;
 for(int i=0;i<9;i++){rows[i].trackID=i+1;memset(rows[i].title,'W',640);strcpy(rows[i].version,"1.0.0");strcpy(rows[i].author,"Very long author display name");}
 tick(0);CHECK(s_saphiRefreshBusy);
 saphiBusy=60;tick(0);CHECK(strstr(drawn,"Project Saphi is busy, waiting 60s"));
 saphiBusy=0;tick(0);CHECK(!strstr(drawn,"Project Saphi is busy"));
 permState=AP_TRACK_CONSENT_LOADING;
 refreshResult=1;tick(0);CHECK(s_saphiCatalogue==(void*)2&&musicStarts==0);
 permState=AP_TRACK_CONSENT_DONE;tick(0);CHECK(musicStarts==1);
 musicResult=1;tick(0);CHECK(s_contentStoreWanted&&musicStarts==1);
 s_contentStoreWanted=0;
 tick(BTN_UP);CHECK(s_saphiSelection[0]==8);tick(BTN_DOWN);CHECK(s_saphiSelection[0]==0);
 tick(BTN_L2);refreshResult=-2;tick(0);CHECK(s_saphiCatalogue==(void*)2&&!s_saphiRefreshBusy);
 strcpy(rows[0].disabledReason,"Files not hosted");tick(BTN_CROSS);CHECK(starts==0);
 rows[0].disabledReason[0]=0;tick(BTN_CROSS);CHECK(starts==1&&s_saphiDownloading);
 tick(BTN_CROSS);CHECK(starts==1);
 installResult=1;tick(0);CHECK(!s_saphiDownloading&&s_contentStoreWanted&&publishCalls==1);
 s_saphiDownloading=1;publishOK=0;installResult=1;tick(0);
 CHECK(strstr(s_saphiMessage,"publication failed")!=NULL);
 publishOK=1;
 /* Tabs in order: Tracks, Racers, Installed, drawn as one bar. */
 tick(0);CHECK(strstr(drawn,"L1\n")&&strstr(drawn,"Tracks\n")&&strstr(drawn,"Racers\n")&&strstr(drawn,"Installed\n")&&strstr(drawn,"R1\n"));
 tick(BTN_R1);CHECK(s_modsRacers&&MM_Mods_Tab()==2);
 /* Racers: no racer comes as a patch, so Select neither shows nor opens the import. */
 tick(0);CHECK(!strstr(drawn,"Import track files"));tick(BTN_SELECT);CHECK(!MM_CustomImport_Active());
 tick(BTN_R1);CHECK(s_contentLibraryTab==1&&!s_modsRacers&&MM_Mods_Tab()==3);
 struct CustomTrackLibraryEntry installed={0};installed.installed=1;strcpy(installed.title,"Installed track");strcpy(installed.manifestSha256,"pin-installed");
 s_contentLibrary.entries=&installed;s_contentLibrary.count=1;s_contentStoreWanted=0;
 /* Installed: Cross opens the track's actions, which own the pad until closed. */
 tick(BTN_CROSS);CHECK(s_modsActions==MODS_ACTIONS_OPEN&&starts==1&&MM_Mods_ConsumesBack());
 tick(0);CHECK(strstr(drawn,"Turn off")&&strstr(drawn,"Remove")&&strstr(drawn,"Check files"));
 tick(BTN_R1);CHECK(s_contentLibraryTab==1);
 tick(BTN_UP);tick(BTN_CROSS);CHECK(s_contentStoreWanted&&s_modsActions==MODS_ACTIONS_CLOSED);
 s_contentStoreWanted=0;
 tick(BTN_CROSS);tick(BTN_DOWN);tick(BTN_CROSS);CHECK(s_modsActions==MODS_ACTIONS_CONFIRM_REMOVE&&removes==0);
 tick(BTN_TRIANGLE);CHECK(s_modsActions==MODS_ACTIONS_OPEN&&removes==0);
 tick(BTN_CROSS);tick(BTN_CROSS);CHECK(removes==1&&s_contentStoreWanted&&!MM_Mods_ConsumesBack());
 s_contentStoreWanted=0;
 /* Off: kept in memory even where the list cannot be saved (no /test folder). */
 tick(BTN_CROSS);tick(BTN_CROSS);CHECK(MM_Mods_IsOff(&installed)&&s_modsActions==MODS_ACTIONS_CLOSED);
 tick(0);CHECK(strstr(drawn,"OFF\n")&&strstr(drawn,"\nOff\n"));
 tick(BTN_CROSS);CHECK(strstr(drawn,"Turn on"));
 tick(BTN_CROSS);CHECK(!MM_Mods_IsOff(&installed));
 /* A built-in track: Turn off and Check files, no Remove; Down from Turn off is Check files. */
 strcpy(installed.local.uuid,"builtin-uuid");s_saphiMessage[0]=0;
 tick(0);CHECK(strstr(drawn,"Built in, cannot")!=NULL);
 tick(BTN_CROSS);tick(0);CHECK(strstr(drawn,"Turn off")&&!strstr(drawn,"Remove")&&strstr(drawn,"Check files"));
 tick(BTN_DOWN);tick(BTN_CROSS);CHECK(s_contentStoreWanted&&removes==1&&s_modsActions==MODS_ACTIONS_CLOSED);
 s_contentStoreWanted=0;installed.local.uuid[0]=0;
 tick(BTN_R2);CHECK(s_contentSearchEditing);strcpy(s_saphiQuery,"no match");textResult=2;tick(0);CHECK(!s_contentSearchEditing&&!s_saphiQuery[0]);
 /* Installed lists the installed racers after the tracks, tagged RACER;
    Cross on one opens its options, as on Racers: off and Remove, no file check. */
 racerInstalledStub=1;s_racerInstalledStale=1;tick(0);tick(BTN_DOWN);
 CHECK(s_saphiSelection[1]==1&&strstr(drawn,"Test Racer\n")&&strstr(drawn,"RACER\n")&&strstr(drawn,"* Options"));
 tick(BTN_CROSS);CHECK(s_modsActions==MODS_ACTIONS_OPEN&&MM_Mods_ConsumesBack());
 tick(0);CHECK(strstr(drawn,"Turn off")&&strstr(drawn,"Remove")&&!strstr(drawn,"Check files"));
 tick(BTN_R1);CHECK(MM_Mods_Tab()==3);
 /* Off: the racer stays listed, tagged OFF, and its options say Turn on. */
 tick(BTN_CROSS);CHECK(s_modsActions==MODS_ACTIONS_CLOSED&&NativeModsOff_Is(NATIVE_MODS_RACER,"r1"));
 tick(0);CHECK(strstr(drawn,"OFF\n")&&strstr(drawn,"Could not save"));
 tick(BTN_CROSS);tick(0);CHECK(strstr(drawn,"Turn on"));tick(BTN_CROSS);CHECK(!NativeModsOff_Is(NATIVE_MODS_RACER,"r1"));
 /* Remove asks first; Triangle goes back to the options, then closes them. */
 tick(BTN_CROSS);tick(BTN_DOWN);tick(BTN_CROSS);CHECK(s_modsActions==MODS_ACTIONS_CONFIRM_REMOVE);
 tick(0);CHECK(strstr(drawn,"Remove this racer"));
 tick(BTN_TRIANGLE);CHECK(s_modsActions==MODS_ACTIONS_OPEN);
 tick(BTN_TRIANGLE);CHECK(s_modsActions==MODS_ACTIONS_CLOSED&&!MM_Mods_ConsumesBack());
 racerInstalledStub=0;s_racerInstalledStale=1;tick(0);s_saphiSelection[1]=0;
 /* L1 goes back to Racers, R1 on to Installed and round to Tracks. */
 tick(BTN_L1);CHECK(s_modsRacers&&MM_Mods_Tab()==2);tick(BTN_R1);CHECK(!s_modsRacers&&s_contentLibraryTab==1);
 /* One track row for two revisions; latest downloadable beats an unavailable current. */
 tick(BTN_R1);CHECK(s_contentLibraryTab==0&&!s_modsRacers);s_saphiSelection[0]=0;
 rows[1].trackID=rows[0].trackID;strcpy(rows[0].version,"1.9.0");strcpy(rows[1].version,"1.10.0");
 rows[1].lev.id=42;rows[1].vrm.id=43;
 tick(BTN_UP);CHECK(s_saphiSelection[0]==7);tick(BTN_DOWN);
 CHECK(MM_CustomSourcePreferred(&rows[1],&rows[0]));
 rows[0].current=1;strcpy(rows[0].disabledReason,"Files not hosted");CHECK(MM_CustomSourcePreferred(&rows[1],&rows[0]));
 rows[0].current=0;rows[0].disabledReason[0]=0;
 tick(BTN_SQUARE);CHECK(s_saphiVersionTrack==rows[0].trackID);tick(0);
 tick(BTN_UP);CHECK(s_saphiSelection[0]==1);tick(BTN_TRIANGLE);CHECK(!s_saphiVersionTrack&&s_saphiSelection[0]==0);
 installed.local.trackID=rows[1].trackID;installed.local.levID=42;installed.local.vrmID=43;strcpy(installed.version,"1.10.0");
 int older;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed);
 /* An installed revision: Cross opens its options instead of downloading it. */
 int before=starts;tick(BTN_CROSS);CHECK(starts==before&&s_modsActions==MODS_ACTIONS_OPEN);
 /* A track with a Saphi id lists Open source page, which opens its page. */
 tick(0);CHECK(strstr(drawn,"Open source page")!=NULL);
 tick(BTN_DOWN);tick(BTN_DOWN);tick(BTN_DOWN);tick(BTN_CROSS);
 CHECK(!strcmp(openedUrl,"https://www.projectsaphi.com/tracks/1")&&s_modsActions==MODS_ACTIONS_CLOSED&&strstr(s_saphiMessage,"Opened"));
 /* Another row restarts the selected name's scroll; the same row does not. */
 {int resets=marqueeResets;tick(0);CHECK(marqueeResets==resets);tick(BTN_DOWN);CHECK(marqueeResets==resets+1);tick(BTN_UP);}
 tick(BTN_CROSS);
 tick(BTN_TRIANGLE);CHECK(s_modsActions==MODS_ACTIONS_CLOSED);
 /* A long option list covers the picture; resting on the row with the
    options closed asks for it. */
 for(int i=0;i<=MODS_PICTURE_WAIT;i++) tick(0);
 CHECK(pictureStarts>=1);
 /* Same track files, but Saphi now lists the track's music: an update, not installed. */
 rows[1].sca.id=77;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==NULL && older==1);
 installed.local.scaID=77;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed && older==0);
 rows[1].sca.id=0;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed && older==0);
 installed.local.scaID=0;
 /* A seed's room UUID and version differ, but both content hashes match. */
 {
   struct CustomSaphiRevision source={0};
   strcpy(source.packageUuid,"catalogue-uuid");source.decrypted=1;
   memset(source.lev.sha256,'a',64);memset(source.vrm.sha256,'b',64);
   strcpy(installed.local.levSha256,source.lev.sha256);
   strcpy(installed.local.vrmSha256,source.vrm.sha256);
   CHECK(MM_CustomSourceInstalled(&source,&older)==&installed && !older);
   source.vrm.sha256[0]='c';CHECK(!MM_CustomSourceInstalled(&source,&older));
   source.vrm.sha256[0]='b';source.lev.sha256[0]='c';CHECK(!MM_CustomSourceInstalled(&source,&older));
   source.lev.sha256[0]=0;source.vrm.sha256[0]=0;
   installed.local.levSha256[0]=installed.local.vrmSha256[0]=0;
   CHECK(!MM_CustomSourceInstalled(&source,&older));
 }
 /* Installed tab: which pages list the track, and why not Arcade (up to two lines). */
 tick(BTN_L1);CHECK(s_contentLibraryTab==1);s_saphiMessage[0]=0;
 installed.local.arcade=1;installed.local.timeTrial=1;tick(0);
 CHECK(strstr(drawn,"\nArcade, Time Trial\n")&&strstr(drawn,"\nFiles verified\n"));
 installed.local.arcade=0;strcpy(installed.local.arcadeReason,"No AI paths");tick(0);
 CHECK(strstr(drawn,"\nTime Trial\n")&&strstr(drawn,"\nNo AI paths\n")&&!strstr(drawn,"verified"));
 strcpy(installed.local.arcadeReason,"Grid: 3 of 8");tick(0);CHECK(strstr(drawn,"\nGrid: 3 of 8\n"));
 installed.local.timeTrial=0;strcpy(installed.local.timeTrialReason,"No lap checkpoints");tick(0);
 CHECK(strstr(drawn,"\nNo races\n")&&strstr(drawn,"\nNo lap checkpoints\n"));
 strcpy(installed.local.timeTrialReason,"Files failed checks");tick(0);
 CHECK(strstr(drawn,"\nFiles failed\nchecks\n"));
 /* A revision the store scan refused stays listed with its reason; a row
    that is only in the catalogue does not. */
 installed.installed=0;installed.scanFailed=1;strcpy(installed.disabledReason,"Hash mismatch");tick(0);
 CHECK(strstr(drawn,"\nNot installed\n")&&(strstr(drawn,"Hash\nmismatch\n")||strstr(drawn,"Hash mismatch\n"))&&!strstr(drawn,"verified"));
 installed.scanFailed=0;strcpy(installed.disabledReason,"Catalogue only");tick(0);
 CHECK(strstr(drawn,"Nothing")&&!strstr(drawn,"Catalogue only"));
 /* Import track files: Select opens it, back closes it before Options can. */
 s_saphiDownloading=0;tick(BTN_SELECT);CHECK(MM_CustomImport_Active());
 folderCount=2;tick(BTN_SQUARE);tick(0);CHECK(strstr(drawn,"Choose a file")&&strstr(drawn,"Pack 1.xdelta"));
 tick(BTN_DOWN);tick(BTN_CROSS);CHECK(scanStarts==1);
 tick(0);CHECK(strstr(drawn,"Reading patch\n37%"));
 tick(BTN_TRIANGLE);CHECK(discards==1&&MM_CustomImport_Active()&&strstr(s_importMessage,"cancelled"));
 tick(BTN_UP);tick(BTN_CROSS);CHECK(pickState==0);tick(0);CHECK(strstr(drawn,"Waiting"));
 tick(BTN_TRIANGLE);CHECK(abandons==1&&MM_CustomImport_Active()&&s_importStage==IMPORT_CHOOSE);
 tick(BTN_CROSS);CHECK(pickState==0);
 pickState=1;tick(0);CHECK(scanStarts==2);
 fakeSummary.count=3;
 fakeSummary.items[0].offered=1;strcpy(fakeSummary.items[0].title,"Snowy Valley");strcpy(fakeSummary.items[0].tags,"Race TT Arcade Relic CTR");
 fakeSummary.items[1].offered=1;memset(fakeSummary.items[1].title,'W',150);
 strcpy(fakeSummary.items[2].title,"LRG2Pancho slot 169");strcpy(fakeSummary.items[2].reason,"Arena: not supported yet");
 scanState=1;tick(0);CHECK(strstr(drawn,"[x] Snowy")&&strstr(drawn,"2 tracks"));
 tick(BTN_DOWN);tick(BTN_DOWN);tick(BTN_SQUARE);tick(0);CHECK(strstr(drawn,"Skipped")&&strstr(drawn,"Arena: not"));
 {
  unsigned char selection[sizeof s_importSelected];
  memcpy(selection,s_importSelected,sizeof selection);memset(s_importSelected,0,sizeof s_importSelected);
  tick(BTN_CROSS);CHECK(strstr(s_importMessage,"Nothing selected")&&strstr(drawn,"Nothing")&&strstr(drawn,"selected."));
  tick(BTN_UP);CHECK(!s_importMessage[0]);
  tick(BTN_DOWN);CHECK(!s_importMessage[0]&&strstr(drawn,"Skipped")&&strstr(drawn,"Arena: not"));
  memcpy(s_importSelected,selection,sizeof selection);
 }
 tick(BTN_UP);tick(BTN_SQUARE);tick(BTN_CROSS);CHECK(installStarts==1&&lastSelected[0]&&!lastSelected[1]&&!lastSelected[2]);
 CHECK(lastWhere==CTR_XDELTA_INSTALL_PACKAGES);
 installState=1;s_contentStoreWanted=0;tick(0);CHECK(strstr(s_importMessage,"Installed 2 tracks")&&s_contentStoreWanted);
 s_contentLibraryTab=0;tick(BTN_CROSS);CHECK(!MM_CustomImport_Active()&&s_contentLibraryTab==1);
 tick(BTN_SELECT);scanState=-1;tick(BTN_CROSS);pickState=1;tick(0);scanState=-2;tick(0);
 CHECK(strstr(drawn,"Patch does not match")||strstr(s_importMessage,"Patch does not match"));
 tick(BTN_TRIANGLE);CHECK(!MM_CustomImport_Active());
 /* A patch dropped on the window opens the import and starts reading it;
    a file that is not a patch says so. A drop during a scan is turned away,
    so Back never starts it. */
 before=scanStarts;dropState=1;tick(0);CHECK(MM_CustomImport_Active()&&scanStarts==before+1&&!strcmp(s_importPath,"/drop/LRG2.xdelta"));
 dropState=1;tick(0);CHECK(dropState==0&&scanStarts==before+1&&strstr(s_importMessage,"Finish or cancel"));
 tick(BTN_TRIANGLE);CHECK(scanStarts==before+1&&s_importStage==IMPORT_CHOOSE);
 tick(BTN_TRIANGLE);dropState=2;tick(0);CHECK(dropState==0&&strstr(s_importMessage,"Drop an .xdelta"));
 tick(BTN_TRIANGLE);CHECK(!MM_CustomImport_Active());
 /* A4-74: Browse lists only tracks whose author said yes, Download refuses
    the rest, and with no permission list Browse says why instead of looking empty. */
 s_contentLibraryTab=0;s_saphiVersionTrack=0;s_saphiQuery[0]=0;s_saphiDownloading=0;s_saphiMessage[0]=0;
 for(int i=0;i<9;i++){rows[i].trackID=i+1;strcpy(rows[i].version,"1.0.0");rows[i].disabledReason[0]=0;rows[i].current=0;}
 CHECK(consentRefreshes>=2); /* the first load and L2 */
 tick(0);{char *p=strstr(drawn,"1/9");CHECK(p!=NULL);}
 permDenied=1;s_saphiSelection[0]=0;tick(0);CHECK(strstr(drawn,"1/8")!=NULL);
 /* The refused row cannot be reached any more; a direct Download of it is refused too. */
 /* Two revisions of the refused track: both left out. The first listed row (track 2) still downloads. */
 {int b=starts;
  rows[1].trackID=1;tick(0);CHECK(strstr(drawn,"1/7")!=NULL);
  rows[1].trackID=2;tick(BTN_CROSS);CHECK(starts==b+1);s_saphiDownloading=0;installResult=-1;}
 permListed=0;tick(0);CHECK(strstr(drawn,"0/0")&&strstr(drawn,"Permission")&&!strstr(drawn,"...")&&!strstr(drawn,"Catalogue unavailable"));
 {int b=starts;tick(BTN_CROSS);CHECK(starts==b);}
 permListed=1;permDenied=-1;
 CHECK(CustomRevision_Compare("2.0.0","1.99.0")>0);
 CHECK(CustomRevision_Compare("1.0.0","1.0.0-rc1")>0);
 CHECK(scrollBars>0);
 /* Tracks rested on a Saphi track: its picture was asked for. */
 CHECK(pictureStarts>=1);
 printf("custom manager: %d checks, %d failures\n",checks,failures);return failures!=0;
}
