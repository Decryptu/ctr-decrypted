#include <common.h>

#ifndef UI_MAP_COLORS
#define UI_MAP_COLORS       data.ptrColor
#define UI_MAP_ARROW_POS    data.playerIconAdvMap.pos
#define UI_MAP_ARROW_COLORS data.playerIconAdvMap.colors
#endif

enum UIMapConstants
{
	UI_MAP_NEUTRAL_COLOR = 0x808080,
	UI_MAP_COLOR_MODE_BLACK = 2,
	UI_MAP_COLOR_MODE_BLUE = 3,
	UI_MAP_BLUE_OUTLINE_COLOR = 0x402000,
	UI_MAP_TPAGE_BLEND_MASK = 0xff9f,
	UI_MAP_TPAGE_BLEND_SHIFT = 5,
	UI_MAP_SEMI_TRANS_CODE_BIT = 2,
	UI_MAP_MODE_0_DEGREES = 0,
	UI_MAP_MODE_90_DEGREES = 1,
	UI_MAP_MODE_180_DEGREES = 2,
	UI_MAP_ICON_Y_OFFSET = 0x10,
	UI_MAP_3P_OFFSET_X = 60,
	UI_MAP_3P_OFFSET_Y = 10,
	UI_MAP_PLAYER_ICON_AI = 0x31,
	UI_MAP_PLAYER_ICON_HUMAN = 0x32,
	UI_MAP_WARPBALL_ICON = 0x20,
	UI_MAP_WARPBALL_TARGET_ICON = 0x21,
	UI_MAP_ICON_GROUP = 5,
	UI_MAP_ARROW_ROT_FLIP = 0x800,
	UI_MAP_ARROW_ROT_FLAG = 0x1000,
	UI_MAP_ICON_SCALE = 0x1000,
	UI_MAP_ADV_ARROW_SCALE = 0x800,
};
void UI_Map_DrawMap(struct Icon *mapTop, struct Icon *mapBottom, s32 posX, s32 posY, struct PrimMem *primMem, u32 *otMem, u8 colorID)
{
	s32 mapBottomWidth;
	s32 mapBottomHeight;
	// NOTE(aalhendi): Keep the two packet-local X values and packed color in
	// their retail registers. Native leaves these ordinary C temporaries.
	register s32 leftX CTR_PSX_REGISTER("$4");
	register s32 bottomX CTR_PSX_REGISTER("$3");
	s32 topY;
	register u32 color CTR_PSX_REGISTER("$18");
	struct UIMapSpawnMetadata *mapMetadata;
	POLY_FT4 *p;
	struct GameTracker *gGT;

	mapMetadata = NULL;

	// draw minimap with neutral/none vertex color, minimap's regular color is white
	color = UI_MAP_NEUTRAL_COLOR;

	// draw map black
	// used for the minimap shadow in the track select screen
	if (colorID == UI_MAP_COLOR_MODE_BLACK)
	{
		colorID = 0;
		color = 0;
	}

	// draw minimap blue
	// used for the minimap outline in the track select screen
	else if (colorID == UI_MAP_COLOR_MODE_BLUE)
	{
		colorID = 0;
		color = UI_MAP_BLUE_OUTLINE_COLOR;
	}

	gGT = GAME_TRACKER;
	if (
#ifdef CTR_NATIVE
	    // NOTE(aalhendi): Native menu/loading states may lack level spawn data.
	    gGT->level1 != NULL && PSX_GET(gGT->level1->ptrSpawnType1) != NULL &&
#endif
	    PSX_GET(gGT->level1->ptrSpawnType1)->count != 0)
	{
		mapMetadata = ST1_GETPOINTER(PSX_GET(gGT->level1->ptrSpawnType1), ST1_MAP);
	}

	// The supplied position is the map's bottom-right corner.
	mapBottomWidth = mapBottom->texLayout.u1 - mapBottom->texLayout.u0;
	mapBottomHeight = mapBottom->texLayout.v2 - mapBottom->texLayout.v0;

	// Menus show both texture halves; gameplay follows the level's map metadata.
	if (((mapMetadata != NULL) && (mapMetadata->topHalfMode == 0)) || ((gGT->gameMode1 & MAIN_MENU) != 0))
	{
		p = (POLY_FT4 *)primMem->cursor;
#ifdef CTR_NATIVE
		// NOTE(aalhendi): Retail assumes HUD packet space remains. Native must
		// respect the same guard used by the other primitive allocators.
		if ((uintptr_t)p > (uintptr_t)primMem->guardEnd)
		{
			return;
		}
#endif
		leftX = posX - (mapTop->texLayout.u1 - mapTop->texLayout.u0);
		topY = posY - (mapTop->texLayout.v2 - mapTop->texLayout.v0 + mapBottomHeight);
		// r0, g0, b0 (vertex color)
		CtrGpu_WriteColorCode(&p->r0, color);
		CtrGpu_WritePackedUVWord(&p->u0, CTR_ReadU32LE(&mapTop->texLayout.u0));
		CtrGpu_WritePackedUVWord(&p->u1, CTR_ReadU32LE(&mapTop->texLayout.u1));
		CtrGpu_WritePackedUVWord(&p->u2, CTR_ReadU32LE(&mapTop->texLayout.u2));
		CtrGpu_WritePackedUV(&p->u3, CTR_ReadU16LE(&mapTop->texLayout.u3));
		p->y2 = posY - mapBottomHeight;
		p->y3 = posY - mapBottomHeight;
		setPolyFT4(p);
		p->x0 = leftX;
		p->y0 = topY;
		p->x1 = posX;
		p->y1 = topY;
		p->x2 = leftX;
		p->x3 = posX;
		if (colorID != 0)
		{
			p->tpage = (p->tpage & UI_MAP_TPAGE_BLEND_MASK) | ((u8)colorID << UI_MAP_TPAGE_BLEND_SHIFT);
		}
		p->code |= UI_MAP_SEMI_TRANS_CODE_BIT;
		AddPrim(otMem, p);
		primMem->cursor = (u8 *)primMem->cursor + sizeof(*p);
	}

	p = (POLY_FT4 *)primMem->cursor;
#ifdef CTR_NATIVE
	if ((uintptr_t)p > (uintptr_t)primMem->guardEnd)
	{
		return;
	}
#endif
	// r0, g0, b0 (vertex color)
	CtrGpu_WriteColorCode(&p->r0, color);
	CtrGpu_WritePackedUVWord(&p->u0, CTR_ReadU32LE(&mapBottom->texLayout.u0));
	CtrGpu_WritePackedUVWord(&p->u1, CTR_ReadU32LE(&mapBottom->texLayout.u1));
	CtrGpu_WritePackedUVWord(&p->u2, CTR_ReadU32LE(&mapBottom->texLayout.u2));
	CtrGpu_WritePackedUV(&p->u3, CTR_ReadU16LE(&mapBottom->texLayout.u3));
	bottomX = posX - mapBottomWidth;
	p->y0 = posY - mapBottomHeight;
	p->y1 = posY - mapBottomHeight;
	setPolyFT4(p);
	p->x0 = bottomX;
	p->x1 = posX;
	p->x2 = bottomX;
	p->y2 = posY;
	p->x3 = posX;
	p->y3 = posY;
	if (colorID != 0)
	{
		p->tpage = (p->tpage & UI_MAP_TPAGE_BLEND_MASK) | ((u8)colorID << UI_MAP_TPAGE_BLEND_SHIFT);
	}
	p->code |= UI_MAP_SEMI_TRANS_CODE_BIT;
	AddPrim(otMem, p);
	primMem->cursor = (u8 *)primMem->cursor + sizeof(*p);
}

void UI_Map_GetIconPos(struct UIMap *map, s32 *posX, s32 *posY)
{
	s32 screenX, screenY;
	s32 originY = map->iconStartY - UI_MAP_ICON_Y_OFFSET;
	s32 worldRangeX = map->worldEndX - map->worldStartX;
	s32 worldRangeY = map->worldEndY - map->worldStartY;
	s32 mode = map->mode;

	if (mode == UI_MAP_MODE_0_DEGREES)
	{
		// 0 degrees
		screenX = map->iconStartX + (s32)((u32)*posX * map->iconSizeX) / worldRangeX;
		screenY = originY + (s32)((u32)*posY * map->iconSizeY * 2) / worldRangeY;
	}

	else if (mode == UI_MAP_MODE_90_DEGREES)
	{
		// 90 degrees
		screenY = originY + (s32)((u32)*posX * map->iconSizeY * 2) / worldRangeX;
		screenX = map->iconStartX - (s32)((u32)*posY * map->iconSizeX) / worldRangeY;
	}

	else if (mode == UI_MAP_MODE_180_DEGREES)
	{
		// 180 degrees
		screenX = map->iconStartX - (s32)((u32)*posX * map->iconSizeX) / worldRangeX;
		screenY = originY - (s32)((u32)*posY * map->iconSizeY * 2) / worldRangeY;
	}

	else
	{
		// 270 degrees
		screenY = originY - (s32)((u32)*posX * map->iconSizeY * 2) / worldRangeX;
		screenX = map->iconStartX + (s32)((u32)*posY * map->iconSizeX) / worldRangeY;
	}

	if (GAME_TRACKER->numPlyrCurrGame == 3)
	{
		screenX -= UI_MAP_3P_OFFSET_X;
		screenY += UI_MAP_3P_OFFSET_Y;
	}

	*posX = screenX;
	*posY = screenY;
	return;
}

// Draw dot for Player on 2D Adv Map
void UI_Map_DrawAdvPlayer(struct UIMap *map, const s32 worldPos[3], s32 unused1, s32 unused2, s16 rot, s16 scale)
{
	s32 posX;
	s32 posY;
	(void)unused1;
	(void)unused2;

	posX = worldPos[0];
	posY = worldPos[2];

	UI_Map_GetIconPos(map, &posX, &posY);

	AH_Map_HubArrow((s16)posX, (s16)posY, UI_MAP_ARROW_POS, (char *)&UI_MAP_ARROW_COLORS + ((FPS_HALF(GAME_TRACKER->timer) & 2) ? sizeof(UI_MAP_ARROW_COLORS[0]) : 0),
	                (s16)scale, (s16)rot);

	return;
}

// Draw icon on map
void UI_Map_DrawRawIcon(struct UIMap *map, const s32 worldPos[3], s32 iconID, s32 colorID, s32 unused, s16 scale)
{
	s32 posX;
	s32 posY;
	struct Icon *icon;
	struct GameTracker *gGT;
	u32 **colors;

	(void)unused;

	posX = worldPos[0];
	posY = worldPos[2];

	UI_Map_GetIconPos(map, &posX, &posY);

	iconID = (s16)iconID;
	colorID = (s16)colorID;
	gGT = GAME_TRACKER;
	colors = &UI_MAP_COLORS[colorID];
	icon = ICONGROUP_GETICON(gGT->iconGroup[UI_MAP_ICON_GROUP], iconID);
	DecalHUD_DrawPolyGT4(icon, posX, posY, &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT, ColorCode_Load(&(*colors)[0]), ColorCode_Load(&(*colors)[1]),
	                     ColorCode_Load(&(*colors)[2]), ColorCode_Load(&(*colors)[3]), 0, (s32)scale);

	return;
}

void UI_Map_DrawDrivers(struct UIMap *map, struct Thread *bucket, s16 *driverIconCounter)
{
	s32 kartColor;
	struct Driver *d;
	struct Instance *inst;
	struct GameTracker *gGT;
	s32 drawColor;
	s32 iconID;
	const s32 *worldPos;
	struct UIMap *drawMap;

	for (; bucket != 0; *driverIconCounter = (u16)*driverIconCounter + 1, bucket = bucket->siblingThread)
	{
		gGT = GAME_TRACKER;
		inst = bucket->inst;
		if (gGT->numPlyrCurrGame != 1 && gGT->numPlyrCurrGame != 3)
		{
			continue;
		}

		d = bucket->object;
		kartColor = (u16)GAME_CHARACTER_IDS[d->driverID] + CRASH_BLUE;

		// NOTE(aalhendi): Prepare one shared icon call in each branch. Separate
		// calls hoist the scale into an extra saved register with GCC 2.8.1.
		if (d->actionsFlagSet & ACTION_BOT)
		{
			drawMap = map;
			worldPos = inst->matrix.t;
			iconID = UI_MAP_PLAYER_ICON_AI;
			// Sign-extend the palette index in place, without signed left-shift overflow.
			drawColor = (u32)kartColor << 16;
			drawColor >>= 16;
		}
		else if (gGT->gameMode1 & ADVENTURE_ARENA)
		{
			UI_Map_DrawAdvPlayer(map, inst->matrix.t, UI_MAP_PLAYER_ICON_HUMAN, (FPS_HALF(gGT->timer) & 2) ? (s16)kartColor : WHITE,
			                     (s16)(((u16)d->rotCurr.y + UI_MAP_ARROW_ROT_FLIP) | UI_MAP_ARROW_ROT_FLAG), UI_MAP_ADV_ARROW_SCALE);
			continue;
		}
		else
		{
			worldPos = inst->matrix.t;
			drawColor = (FPS_HALF(gGT->timer) & 2) ? (s16)kartColor : WHITE;
			drawMap = map;
			iconID = UI_MAP_PLAYER_ICON_HUMAN;
		}
		UI_Map_DrawRawIcon(drawMap, worldPos, iconID, drawColor, 0, UI_MAP_ICON_SCALE);
	}
	return;
}

void UI_Map_DrawGhosts(struct UIMap *map, struct Thread *bucket)
{
	s32 color;
	struct Driver *d;
	struct Instance *inst;

	for (/* bucket */; bucket != 0; bucket = bucket->siblingThread)
	{
		d = bucket->object;
		inst = bucket->inst;
#ifdef CTR_NATIVE
		// NOTE(aalhendi): An absent/unallocated ghost has no drawable instance.
		if (d == NULL || inst == NULL)
		{
			continue;
		}
#endif

		// if ghost not initialized
		if (d->ghostBoolInit == 0)
		{
			continue;
		}

		// Staff ghosts: N. Tropy is blue; Oxide flashes white/red.
		if (d->ghostID != 0)
		{
			s32 oxideOpen = (GAME_SAVE.progress.highScoreTracks[GAME_TRACKER->levelID].timeTrialFlags & TT_NTROPY_BEATEN) != 0;
#ifdef CTR_NATIVE
			// No staff ghost on a custom track or at 200cc (TimeTrialRecords_OffCard).
			if (TimeTrialRecords_OffCard())
			{
				oxideOpen = 0;
			}
#endif
			color = oxideOpen ? ((FPS_HALF(GAME_TRACKER->timer) & 1) ? WHITE : RED) : TROPY_LIGHT_BLUE;
		}

		// The player's recorded ghost flashes blue/red.
		else
		{
			color = (FPS_HALF(GAME_TRACKER->timer) & 1) ? CRASH_BLUE : CORTEX_RED;
		}

		UI_Map_DrawRawIcon(map, &inst->matrix.t[0], UI_MAP_PLAYER_ICON_AI, color, 0, UI_MAP_ICON_SCALE);
	}
	return;
}

void UI_Map_DrawTracking(struct UIMap *map, struct Thread *bucket)
{
	struct Instance *inst;
	struct TrackerWeapon *tw;
	struct Driver *d;

	for (/* bucket */; bucket != 0; bucket = bucket->siblingThread)
	{
		// thread -> instance
		inst = bucket->inst;

		// instance -> model -> modelID != warpball
		if (inst->model->id != DYNAMIC_WARPBALL)
		{
			continue;
		}

		// draw warpball
		UI_Map_DrawRawIcon(map, &inst->matrix.t[0], UI_MAP_WARPBALL_ICON, 0, 0, UI_MAP_ICON_SCALE);

		// driver target
		tw = (struct TrackerWeapon *)inst->thread->object;
		d = tw->driverTarget;

		// check if target exists
		if (d == 0)
		{
			continue;
		}
#ifdef CTR_NATIVE
		if (d->instSelf == NULL)
		{
			continue;
		}
#endif

		// The target flashes between the white and red gradients.
		UI_Map_DrawRawIcon(map, &d->instSelf->matrix.t[0], UI_MAP_WARPBALL_TARGET_ICON, (FPS_HALF(GAME_TRACKER->timer) & 1) ? RED : WHITE, 0, UI_MAP_ICON_SCALE);
	}
	return;
}

#if defined(CTR_NATIVE) && defined(CTR_CUSTOM_TRACKS)
// Minimap sanity for custom levels (A4-64). The decision and the measurements
// behind it are in native_custom_tracks_policy.h ("Minimap sanity").
static int s_ctMinimapOverrideLev;
static int s_ctMinimapLevelIsCustom; // the last loaded level came from a custom override
static int s_ctMinimapMode = CTR_POLICY_MINIMAP_TEXTURE;

// The level the mode was decided for. A save-state restore brings back a level
// and its VRAM without running the loader; NativeCheckpoint_Restore then calls
// UI_Map_CustomAfterRestore, which measures the restored VRAM again. As a second
// guard, a mode whose level, icons or icon layouts no longer match falls back
// to the texture path.
static struct
{
	struct Level *level;
	struct Icon *top, *bottom;
	u8 topLayout[12], bottomLayout[12];
} s_ctMinimapFor;

static int UI_Map_CustomSameLevel(struct GameTracker *gGT)
{
	struct Icon *top = gGT->ptrIcons[3], *bottom = gGT->ptrIcons[4];

	return gGT->level1 == s_ctMinimapFor.level && top == s_ctMinimapFor.top && bottom == s_ctMinimapFor.bottom &&
	       (top == NULL || memcmp(&top->texLayout, s_ctMinimapFor.topLayout, 12) == 0) &&
	       (bottom == NULL || memcmp(&bottom->texLayout, s_ctMinimapFor.bottomLayout, 12) == 0);
}

void UI_Map_CustomNoteOverrideLev(void)
{
	s_ctMinimapOverrideLev = 1;
}

int UI_Map_CustomMode(void)
{
	if (s_ctMinimapMode == CTR_POLICY_MINIMAP_TEXTURE || !UI_Map_CustomSameLevel(sdata->gGT))
		return CTR_POLICY_MINIMAP_TEXTURE;
	return s_ctMinimapMode;
}

// Off-grey texels of one icon, read back from VRAM. Returns 1 when the icon is
// usable. A layout with the reserved colour depth, or a rect past the edge of
// VRAM, is left as usable: the retail path draws it as before.
static int UI_Map_CustomIconUsable(struct Icon *icon, unsigned long *nonGreyOut, unsigned long *totalOut)
{
	static u16 tex[256 * 256]; // a 15-bit page is 256 halfwords wide
	static u16 clut[256];
	struct CustomTrackMinimapRects r;
	RECT rect;
	void *texDst = tex, *clutDst = clut; // StoreImage takes u32 *; the rows are halfwords

	*nonGreyOut = 0;
	*totalOut = 0;
	if (icon == NULL)
		return 0;
	if (!CustomTrackPolicy_MinimapIconRects((const unsigned char *)&icon->texLayout, &r))
		return 1;
	if (r.clutW == 0)
		memset(clut, 0, sizeof clut);
	if (r.texW <= 0 || r.texW > 256 || r.texH <= 0 || r.texH > 256 || r.texX + r.texW > 1024 || r.texY + r.texH > 512 ||
	    (r.clutW > 0 && (r.clutX + r.clutW > 1024 || r.clutY >= 512)))
		return 1;

	rect.x = (s16)r.texX;
	rect.y = (s16)r.texY;
	rect.w = (s16)r.texW;
	rect.h = (s16)r.texH;
	StoreImage(&rect, (u32 *)texDst);
	if (r.clutW > 0)
	{
		rect.x = (s16)r.clutX;
		rect.y = (s16)r.clutY;
		rect.w = (s16)r.clutW;
		rect.h = 1;
		StoreImage(&rect, (u32 *)clutDst);
	}

	*nonGreyOut = CustomTrackPolicy_MinimapNonGrey(&r, tex, clut, totalOut);
	return CustomTrackPolicy_MinimapHalfUsable(*nonGreyOut, *totalOut);
}

static void UI_Map_CustomDecide(struct GameTracker *gGT, int isCustom)
{
	struct Level *lev = gGT->level1;
	unsigned long bad3, tot3, bad4, tot4;
	int top, bottom, outline = 0;
	struct UIMap *map = NULL;

	s_ctMinimapMode = CTR_POLICY_MINIMAP_TEXTURE;
	if (!isCustom || lev == NULL)
		return;

	top = UI_Map_CustomIconUsable(gGT->ptrIcons[3], &bad3, &tot3);
	bottom = UI_Map_CustomIconUsable(gGT->ptrIcons[4], &bad4, &tot4);

	if (PSX_GET(lev->ptrSpawnType1) != NULL && PSX_GET(lev->ptrSpawnType1)->count != 0)
		map = ST1_GETPOINTER(PSX_GET(lev->ptrSpawnType1), ST1_MAP);
	if (map != NULL && PSX_GET(lev->ptr_restart_points) != NULL)
	{
		outline = CustomTrackPolicy_MinimapOutlineUsable(map->worldEndX, map->worldEndY, map->worldStartX, map->worldStartY,
		                                                 map->iconSizeX, map->iconSizeY, map->mode, lev->cnt_restart_points);
	}

	s_ctMinimapMode = CustomTrackPolicy_MinimapMode(top && bottom, outline);
	s_ctMinimapFor.level = lev;
	s_ctMinimapFor.top = gGT->ptrIcons[3];
	s_ctMinimapFor.bottom = gGT->ptrIcons[4];
	if (s_ctMinimapFor.top != NULL)
		memcpy(s_ctMinimapFor.topLayout, &s_ctMinimapFor.top->texLayout, 12);
	if (s_ctMinimapFor.bottom != NULL)
		memcpy(s_ctMinimapFor.bottomLayout, &s_ctMinimapFor.bottom->texLayout, 12);
	if (s_ctMinimapMode != CTR_POLICY_MINIMAP_TEXTURE)
	{
		CustomTrack_Log("[CustomTracks] minimap texture is not a minimap (off-grey texels %lu/%lu and %lu/%lu); %s\n", bad3, tot3,
		                bad4, tot4,
		                s_ctMinimapMode == CTR_POLICY_MINIMAP_OUTLINE ? "drawing the checkpoint outline" : "minimap hidden");
	}
}

void UI_Map_CustomEvaluate(struct GameTracker *gGT)
{
	s_ctMinimapLevelIsCustom = s_ctMinimapOverrideLev;
	s_ctMinimapOverrideLev = 0;
	UI_Map_CustomDecide(gGT, s_ctMinimapLevelIsCustom);
}

// A restored state is the same level kind as the one loaded: with custom
// packages a restore across tracks is refused (native_checkpoint.c), and the
// VRAM is measured again, so a state saved on another level cannot carry its
// mode across.
void UI_Map_CustomAfterRestore(struct GameTracker *gGT)
{
	UI_Map_CustomDecide(gGT, s_ctMinimapLevelIsCustom);
}

// One outline segment as a three-pixel POLY_F4, thickened across its minor
// axis, about the stroke width of a retail minimap outline.
static int UI_Map_CustomSegment(struct PrimMem *primMem, uint32_t *otMem, int x0, int y0, int x1, int y1)
{
	POLY_F4 *p = (POLY_F4 *)primMem->cursor;
	int dx = x1 - x0, dy = y1 - y0;
	int ox = 0, oy = 0;

	if (!CustomTrackPolicy_PrimFits(primMem->cursor, sizeof(POLY_F4), primMem->guardEnd))
		return 0;
	if ((dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy))
		oy = 3;
	else
		ox = 3;

	CtrGpu_WriteColorCode(&p->r0, 0xffffff);
	setPolyF4(p);
	p->x0 = (s16)x0;
	p->y0 = (s16)y0;
	p->x1 = (s16)x1;
	p->y1 = (s16)y1;
	p->x2 = (s16)(x0 + ox);
	p->y2 = (s16)(y0 + oy);
	p->x3 = (s16)(x1 + ox);
	p->y3 = (s16)(y1 + oy);
	AddPrim(otMem, p);
	primMem->cursor = p + 1;
	return 1;
}

void UI_Map_CustomDraw(struct UIMap *ptrMap, struct PrimMem *primMem, uint32_t *otMem)
{
	struct Level *lev = sdata->gGT->level1;
	struct CheckpointNode *cp;
	int count, i, k;

	if (UI_Map_CustomMode() != CTR_POLICY_MINIMAP_OUTLINE || ptrMap == NULL || lev == NULL)
		return;
	cp = PSX_GET(lev->ptr_restart_points);
	count = lev->cnt_restart_points;
	if (cp == NULL || count < 2 || count > 255)
		return;

	for (i = 0; i < count; i++)
	{
		const u8 next[3] = {cp[i].nextIndex_forward, cp[i].nextIndex_left, cp[i].nextIndex_right};
		for (k = 0; k < 3; k++)
		{
			int ax = cp[i].pos.x, ay = cp[i].pos.z, bx, by;
			if (next[k] >= count)
				continue;
			bx = cp[next[k]].pos.x;
			by = cp[next[k]].pos.z;
			UI_Map_GetIconPos(ptrMap, &ax, &ay);
			UI_Map_GetIconPos(ptrMap, &bx, &by);
			if (!UI_Map_CustomSegment(primMem, otMem, ax, ay, bx, by))
				return;
		}
	}
}
#endif
