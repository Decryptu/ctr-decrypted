#include <common.h>

// Movers: what moves in a Mario Kart DS course, as level instances with a thread
// (docs/TRACK-CONVERTER.md#movers). Each InstDef holds its record list's index in
// unk28 and CONVERTED_MOVER_ID in modelID. The lists are the level's
// ptrSpawnType2 entries, written by tools/tracks/lev_patch.py:
//
//   0  kind, speed in level units a second, damage (RB_Hazard_HurtDriver) | flags
//   1  half the hit box, level units, in the mover's own axes; x 0: it hits nothing
//   2  a, b, c, by kind (below)
//   3-5  its placed rotation, rows, 4096 is one
//   6  the middle of the hit box, from the origin, in its own axes
//   7+   MOVER_PATH: the path
//
// a, b, c: PATH: mode, first point, 0; with MOVER_FLAG_SWAY its last record is its sway's (Mover_Sway). SPIN: axis, 4096ths of a turn a second,
// less than 0 the other way round, and for a rim a kart rides how level the rim must be
// under it to carry it (4096 is level); with a record after the fixed ones, it turns
// for that many ticks, speeds up and slows down over y ticks, stops for z, and
// turns back, as MKDS's cogs do.
// SWING: axis, period in ms, angle at its peak. ORBIT: radius, period in ms, phase in ms, in its own x, y plane.
// PULSE: period in ms, how long it is out, phase in ms: it grows out of its origin
// and hits only then, as a flame jet.
// KEYS: where it is over time, worked out by tools/tracks/mkds_motion.py from the
// object's update code. Speed: ms a key. a: the key it runs on from after the last,
// b: laps added to a gate's each time it comes round, c: the key it starts at.
// Record 7: its scale grows by x (4096 is its placed size) a second up to y; z gates.
// Then two records a gate: the key that waits, how near a kart must come, the lap the
// race must reach; the point it must come near. Then the keys; MOVER_KEY_HIDDEN in y:
// it is not there. With MOVER_FLAG_ANIM_KEYS, as many records again after them: the tick of
// its animation at each key, in x, which it plays forward between them, and on
// at a tick a tick while a gate holds it; in y, the step of its texture pattern it shows
// from that key (Mover_Pattern).
// STILL: stays where it is placed, and only hits. a: the tick its animation starts at
// (Mover_Animate), for a model that has one.
// Bits 4-7 of the damage word: what it does when a kart with the mask, CTR's Star,
// strikes it (MOVER_STRUCK_*), or MOVER_STRUCK_TOUCHED: what it does when any kart touches
// it; MOVER_FLAG_STAR_WALL: SOLID stops that kart too, else it rams through. A Pokey's part
// (MOVER_FLAG_SWAY) breaks the whole Pokey apart when such a kart strikes it.
// TURNS: stays where it is placed and turns by keys, worked out by mkds_motion.py (a fire
// plant's head, Waluigi Pinball's drums). Speed: ms a key. a, b: the axes of its first and
// second turn. Records 7+: the keys, its first and second angle, 4096ths of a turn, and
// the tick of its animation, for a model that has one. The last key is where the first
// starts again.
// CHOMP: a staked Chain Chomp, run here tick by tick as MKDS's 0x196 (Mover_Chomp). a, b,
// c: its leash, how near the player's kart comes for it to lunge, how far from the stake
// it stops coming back. Record 7: the stake, at the height of the plane it hops on.
// Record 8: the nearest and farthest it wanders from the stake, level units a world unit
// times 256.
// LINK: a chain's link, between a stake and its Chomp. a: the Chomp's list, b: how far
// along (4096ths), c: how far it sags. Record 7: the stake's top. Record 8: the plane's height.
// GHOST: a Boo, MKDS's 0x13b, one of a group's six (Mover_Ghost). a: how near the player's
// kart comes for the group to show, b: which of the six, c: level units a world unit
// times 256. Record 7: the group's point.

#if defined(CTR_NATIVE)
#include <math.h>

void NativeDev_TrackMover(int list, int x, int y, int z);
void NativeDev_MoverHit(int list, int driver, int what);

enum
{
	MOVER_EVENT_PUSH = 1,
	MOVER_EVENT_HURT = 2,
	MOVER_EVENT_CRATE = 4,
	MOVER_EVENT_STRUCK = 8,
};

enum
{
	MOVER_PATH,
	MOVER_SPIN,
	MOVER_SWING,
	MOVER_HOP_UNUSED, // keeps the numbers the converter writes
	MOVER_ORBIT,
	MOVER_PULSE,
	MOVER_KEYS,
	MOVER_STILL,
	MOVER_TURNS,
	MOVER_CHOMP,
	MOVER_LINK,
	MOVER_GHOST,
	MOVER_GRASS_PROJECTILE,
	MOVER_SKY_SPRITES,
	MOVER_EXHAUST,
	MOVER_BURST_SPRITES,

	MOVER_PATH_LOOP = 0,
	MOVER_PATH_BACK_AND_FORTH = 1,
	MOVER_PATH_RESTART = 2,

	MOVER_FLAG_FACE_PATH = 0x100,
	MOVER_FLAG_ROLL = 0x200,
	MOVER_FLAG_SOLID = 0x1000,   // a kart stops at its box, and cannot be caught inside
	MOVER_FLAG_CARRIES = 0x2000, // a floor: a kart on it turns with it
	MOVER_FLAG_DROPS = 0x8000,   // KEYS: hurts only when it drops, and is merely solid otherwise
	MOVER_FLAG_ANIM_KEYS = 0x4000, // KEYS: the second half of its keys are its animation's tick at each key
	MOVER_ITEM_BOX = 4,          // in place of a damage: it breaks as a weapon crate does
	MOVER_MOST_LISTS = 512,
	MOVER_DAMAGE_MASK = 0x07,
	MOVER_FLAG_STRIKE_ON_HIT = 0x08, // ordinary hazard damage can trigger the strike reaction
	MOVER_STRIKE_SHIFT = 4,      // what a kart with the mask does to it (MOVER_STRUCK_*), CTR's Star
	MOVER_STRIKE_MASK = 0xf0,
	MOVER_FLAG_STAR_WALL = 0x400, // SOLID stops a kart with the mask too; else it rams through
	MOVER_FLAG_SWAY = 0x800,     // PATH: a Pokey's part, swaying on the parts under it (Mover_Sway)

	MOVER_RECORD_MIDDLE = 6,
	MOVER_RECORD_POINTS = 7,
	MOVER_RECORD_GATES = 8,
	MOVER_KEY_HIDDEN = -32768,
	MOVER_DROP_KEY = 64,         // level units a key: what is slower does not crush
	MOVER_SCALE_ONE = 4096,
	MOVER_KART_RADIUS = 48,
	MOVER_TURN_MS = 250,
	MOVER_HIT_SOUND = 0x71,
	MOVER_HIT_GRACE = 120,	// frames: a kart just hit is let through, or what turns would carry it round for good
	MOVER_LEVEL_AXIS = 2048, // an axis this far from the vertical pushes a kart along the ground
	MOVER_FLAME_GROW = 550,
	MOVER_FLAME_SHRINK = 1667,
	MOVER_ON_FLOOR = 96, // level units over a turning floor's top that a kart rides it
	MOVER_TICK_MS_X3 = 50, // three ticks of the game's objects
	MOVER_PIECE_WHEEL = 2,  // InstDef _pad_scale: a piece that turns about its own x too, a tyre
	MOVER_WHEEL_TURN = 5760, // 4096ths of a turn a second: MKDS's 0x600 of 65536 a tick
	MOVER_PIECE_TURNS = 16, // _pad_scale this far from 0 or further: a wheel turning at its own rate,
	MOVER_PIECE_TURN_UNIT = 4, // _pad_scale times this many 4096ths of a turn a second (MK64's)
};

struct ConvertedMover
{
	s32 list;
	s32 segment;
	s32 direction;
	float along;
	u32 timeMS;
	float faceX, faceZ;
	s32 rollAngle;
	s32 homeX, homeY, homeZ; // a shot: how far its path is from where it was fired
	s32 hitShare;            // of its hit box, 4096 is as placed; 0 is the same
	s32 harmless;            // this frame it hurts nothing
	u32 heldMS;              // KEYS: how long gates have held it, its animation playing on meanwhile
	u32 patternStep;         // which of its model's texture pattern's tables it draws with (Mover_Pattern)
};

// A thread's object comes from the small pool, which refuses one this big or bigger.
CTR_STATIC_ASSERT(sizeof(struct ConvertedMover) < THREAD_SMALL_STACK_SIZE - sizeof(struct Item));

static const SVec3 *Mover_Records(const struct ConvertedMover *mover)
{
	return PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2)[mover->list].coords.positions);
}

// Where each mover is, for a shot to start from the cannon that fires it.
static s32 s_moverAt[MOVER_MOST_LISTS][3];
static s16 s_moverForward[MOVER_MOST_LISTS][2];
static u32 s_moverTimeMS[MOVER_MOST_LISTS];
static int s_hasViewEffects;

static int Mover_NumPoints(const struct ConvertedMover *mover)
{
	const int sway = ((u16)Mover_Records(mover)[0].z & MOVER_FLAG_SWAY) != 0; // its last record is its sway's

	return PSX_GET(GAME_TRACKER->level1->ptrSpawnType2)[mover->list].numCoords - MOVER_RECORD_POINTS - sway;
}

static void Mover_Identity(s32 m[3][3])
{
	memset(m, 0, sizeof(s32) * 9);
	m[0][0] = m[1][1] = m[2][2] = 4096;
}

static void Mover_Multiply(s32 out[3][3], s32 a[3][3], s32 b[3][3])
{
	s32 r[3][3];

	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			r[i][j] = (a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j]) >> 12;
		}
	}
	memcpy(out, r, sizeof(r));
}

// A turn round the mover's own x, y or z axis; 4096 is a full turn.
static void Mover_AxisTurn(s32 m[3][3], int axis, s32 angle)
{
	const int a = (axis + 1) % 3, b = (axis + 2) % 3;
	const s32 s = MATH_Sin(angle), c = MATH_Cos(angle);

	Mover_Identity(m);
	m[a][a] = c;
	m[a][b] = -s;
	m[b][a] = s;
	m[b][b] = c;
}

static void Mover_Base(const SVec3 *records, s32 m[3][3])
{
	for (int row = 0; row < 3; row++)
	{
		m[row][0] = records[3 + row].x;
		m[row][1] = records[3 + row].y;
		m[row][2] = records[3 + row].z;
	}
}

static void Mover_Store(struct Instance *inst, s32 m[3][3])
{
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			inst->matrix.m[i][j] = (s16)m[i][j];
		}
	}
}

static float Mover_SegmentLength(const SVec3 *a, const SVec3 *b)
{
	const float dx = (float)b->x - a->x, dy = (float)b->y - a->y, dz = (float)b->z - a->z;

	return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void Mover_Walk(struct ConvertedMover *mover, const SVec3 *points, int count, int mode, float distance)
{
	while (distance > 0)
	{
		int next = mover->segment + mover->direction;
		float length;

		if ((next < 0) || (next >= count))
		{
			if (mode == MOVER_PATH_LOOP)
			{
				next = (next + count) % count;
			}
			else if (mode == MOVER_PATH_BACK_AND_FORTH)
			{
				mover->direction = -mover->direction;
				next = mover->segment + mover->direction;
			}
			else
			{
				mover->segment = 0;
				mover->along = 0;
				mover->faceX = 0; // it starts again facing the way it goes, at once
				mover->faceZ = 0;
				return;
			}
		}

		length = Mover_SegmentLength(&points[mover->segment], &points[next]);
		if (mover->along + distance < length)
		{
			mover->along += distance;
			return;
		}

		distance -= length - mover->along;
		mover->along = 0;
		mover->segment = next;
	}
}

// The speed of a cog in its cycle, 0 to 1, and which way: speeds up, turns, slows
// down, waits, then the same the other way.
static float Mover_CycleSpeed(u32 timeMS, const SVec3 *cycle)
{
	const u32 cruise = cycle->x * MOVER_TICK_MS_X3 / 3, ramp = cycle->y * MOVER_TICK_MS_X3 / 3, pause = cycle->z * MOVER_TICK_MS_X3 / 3;
	const u32 length = ramp + cruise + ramp + pause;
	const u32 number = timeMS / length, at = timeMS % length;
	const float way = (number & 1) ? -1.0f : 1.0f;

	if (at < ramp)
	{
		return way * at / ramp;
	}
	if (at < ramp + cruise)
	{
		return way;
	}
	if (at < ramp + cruise + ramp)
	{
		return way * (ramp + cruise + ramp - at) / ramp;
	}
	return 0;
}

// A kart on a turning floor goes round with it, about the axis it turns on. Where that
// axis stands up, the floor is the flat top (a cog, Bowser Castle's room) and the kart
// turns with it too; where it lies, the floor is the rim (a wheel, a rolling log).
static void Mover_Carry(const struct Instance *inst, const SVec3 *records, s32 m[3][3], s32 turn)
{
	const int axis = records[2].x, a = (axis + 1) % 3, b = (axis + 2) % 3;
	const float radius = (float)records[1].x, length = (float)records[1].y;
	const float ax = m[0][axis] / 4096.0f, ay = m[1][axis] / 4096.0f, az = m[2][axis] / 4096.0f;
	const int upright = abs(m[1][axis]) >= MOVER_LEVEL_AXIS;
	const float s = MATH_Sin(turn) / 4096.0f, c = MATH_Cos(turn) / 4096.0f;

	for (int i = 0; i < 8; i++)
	{
		struct Driver *driver = GAME_TRACKER->drivers[i];
		float d[3], along, across, turned[3];

		if (driver == NULL)
		{
			continue;
		}

		d[0] = (float)(driver->instSelf->matrix.t[0] - inst->matrix.t[0]);
		d[1] = (float)(driver->instSelf->matrix.t[1] - inst->matrix.t[1]);
		d[2] = (float)(driver->instSelf->matrix.t[2] - inst->matrix.t[2]);
		along = d[0] * ax + d[1] * ay + d[2] * az;
		{
			const float la = (d[0] * m[0][a] + d[1] * m[1][a] + d[2] * m[2][a]) / 4096.0f;
			const float lb = (d[0] * m[0][b] + d[1] * m[1][b] + d[2] * m[2][b]) / 4096.0f;
			across = sqrtf(la * la + lb * lb);
		}
		// a rim runs from the origin (the model's top face) through the thickness: measured
		// from its middle, as the hit box is, and only a kart over it, not one beside it on
		// the road (MKDS 0x20e0764: the flat faces are walls)
		const SVec3 *middle = &records[MOVER_RECORD_MIDDLE];
		const float rim = along - (float)((axis == 0) ? middle->x : (axis == 1) ? middle->y : middle->z);
		// how level the rim is under the kart: the up part of the way out from the axis.
		// MKDS lets a kart go where that falls under the object's limit (records[2].z).
		const float level = (across > 0.0f) ? (d[1] - ay * along) / across : 0.0f;

		if (upright ? ((fabsf(along) > MOVER_ON_FLOOR) || (across > radius + MOVER_KART_RADIUS))
		            : ((fabsf(across - radius) > MOVER_ON_FLOOR) || (fabsf(rim) > length) || (level * 4096.0f < (float)records[2].z) || (d[1] < 0)))
		{
			continue;
		}

		// d turned about the axis (Rodrigues)
		{
			const float cx = ay * d[2] - az * d[1], cy = az * d[0] - ax * d[2], cz = ax * d[1] - ay * d[0];
			turned[0] = d[0] * c + cx * s + ax * along * (1 - c);
			turned[1] = d[1] * c + cy * s + ay * along * (1 - c);
			turned[2] = d[2] * c + cz * s + az * along * (1 - c);
		}
		{
			const s32 dx = (s32)((turned[0] - d[0]) * 256), dz = (s32)((turned[2] - d[2]) * 256);
			const s32 dy = upright ? 0 : (s32)((turned[1] - d[1]) * 256);

			// a player's kart is carried through its sweep, so walls stop it
			// (COLL_MOVED_AddCarry); a CPU kart keeps to its path and is placed
			if (driver->actionsFlagSet & ACTION_BOT)
			{
				driver->posCurr.x += dx;
				driver->posCurr.y += dy;
				driver->posCurr.z += dz;
			}
			else
			{
				COLL_MOVED_AddCarry(driver, dx, dy, dz);
			}
		}
		if (upright)
		{
			driver->angle += (ay > 0) ? turn : -turn;
		}
	}
}

// The way between two angles of a turn, 4096 a turn, the short way round.
static s32 Mover_AngleBetween(s32 from, s32 to)
{
	return ((to - from + 2048) & 0xfff) - 2048;
}

static u32 Mover_AnimLoop(const struct Instance *inst);

static void Mover_TurnByKeys(struct Instance *inst, const struct ConvertedMover *mover, const SVec3 *records, s32 m[3][3])
{
	const u32 loop = Mover_AnimLoop(inst);
	const SVec3 *keys = &records[MOVER_RECORD_POINTS];
	const int count = Mover_NumPoints(mover);
	const u32 step = (u32)records[0].y;
	const u32 period = (count > 1) ? (u32)(count - 1) * step : 1;
	const u32 clock = mover->timeMS % period;
	const u32 key = clock / step;
	const s32 part = (s32)((clock % step) * 4096 / step);
	s32 turn[3][3];

	if (count == 0)
	{
		return;
	}
	const SVec3 *from = &keys[key], *to = &keys[(key + 1 < (u32)count) ? (key + 1) : key];

	Mover_AxisTurn(turn, records[2].x, (from->x + ((Mover_AngleBetween(from->x, to->x) * part) >> 12)) & 0xfff);
	Mover_Multiply(m, m, turn);
	Mover_AxisTurn(turn, records[2].y, (from->y + ((Mover_AngleBetween(from->y, to->y) * part) >> 12)) & 0xfff);
	Mover_Multiply(m, m, turn);
	if (loop != 0)
	{
		const u32 ahead = ((u16)to->z + loop - (u16)from->z % loop) % loop;

		inst->animIndex = 0;
		inst->animFrame = (s16)(((u16)from->z % loop + ((ahead * part) >> 12)) % loop);
	}
}

// Turns towards the way it goes, over MOVER_TURN_MS.
static void Mover_Face(struct ConvertedMover *mover, int flags, s32 m[3][3], float wantX, float wantZ, s32 dt)
{
	const float share = (dt < MOVER_TURN_MS) ? ((float)dt / MOVER_TURN_MS) : 1.0f;
	float size;

	if (!(flags & MOVER_FLAG_FACE_PATH))
	{
		return;
	}

	mover->faceX += (wantX - mover->faceX) * share;
	mover->faceZ += (wantZ - mover->faceZ) * share;
	size = sqrtf(mover->faceX * mover->faceX + mover->faceZ * mover->faceZ);
	if (size > 0.001f)
	{
		const s32 fx = (s32)(mover->faceX / size * 4096), fz = (s32)(mover->faceZ / size * 4096);

		Mover_Identity(m);
		m[0][0] = fz;
		m[0][2] = fx;
		m[2][0] = -fx;
		m[2][2] = fz;
	}
}

static void Mover_Roll(struct ConvertedMover *mover, const SVec3 *records, int flags, s32 m[3][3], float distance)
{
	if (flags & MOVER_FLAG_ROLL)
	{
		s32 roll[3][3];
		const s32 radius = records[1].y ? records[1].y : 64;

		mover->rollAngle = (mover->rollAngle + (s32)(distance * 4096 / (6.283f * radius))) & 0xfff;
		Mover_AxisTurn(roll, 0, mover->rollAngle);
		Mover_Multiply(m, m, roll);
	}
}

static void Mover_FollowPath(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records, s32 m[3][3], s32 dt)
{
	const SVec3 *points = &records[MOVER_RECORD_POINTS];
	const int count = Mover_NumPoints(mover);
	const int mode = records[2].x;
	const int flags = (u16)records[0].z;
	const float distance = (float)records[0].y * dt / 1000.0f;
	int next;
	float length, part;
	const SVec3 *from, *to;

	Mover_Walk(mover, points, count, mode, distance);
	next = mover->segment + mover->direction;
	if ((next < 0) || (next >= count))
	{
		next = (mode == MOVER_PATH_LOOP) ? ((next + count) % count) : mover->segment;
	}

	from = &points[mover->segment];
	to = &points[next];
	length = Mover_SegmentLength(from, to);
	part = (length > 0) ? (mover->along / length) : 0;
	inst->matrix.t[0] = (s32)(from->x + ((float)to->x - from->x) * part);
	inst->matrix.t[1] = (s32)(from->y + ((float)to->y - from->y) * part);
	inst->matrix.t[2] = (s32)(from->z + ((float)to->z - from->z) * part);
	if (records[2].z != 0)
	{
		// a shot: its path starts at the cannon's place when it was fired
		const s32 *cannon = s_moverAt[records[2].z - 1];

		if (mover->segment < mover->rollAngle)
		{
			mover->homeX = cannon[0] - points[0].x;
			mover->homeZ = cannon[2] - points[0].z;
		}
		mover->rollAngle = mover->segment;
		inst->matrix.t[0] += mover->homeX;
		inst->matrix.t[2] += mover->homeZ;
	}

	Mover_Base(records, m);
	if (length > 0)
	{
		Mover_Face(mover, flags, m, ((float)to->x - from->x) / length, ((float)to->z - from->z) / length, dt);
	}
	Mover_Roll(mover, records, flags, m, distance);
}

// A model too big for one instance is in pieces (tools/tracks/mkds_movers.py, build_model),
// an instance each on the same list. InstDef _pad_scale is not 0 on every piece but the first,
// which alone has a thread: it moves, tests karts and carries them, and puts the others
// where they are drawn. InstDef rot is where a piece is from the object's origin, in its
// own axes. A wheel (MOVER_PIECE_WHEEL, or MOVER_PIECE_TURNS on) turns about its own x too.

// A mover's polygons go into the frame's ordering table each at its own depth
// (RenderBucket_SpreadsOverOT), the middle of the polygon, and a kart, which does
// not test depth, at its own middle. The level's floor goes in at each quad's
// farthest corner, behind what stands on it. A floor a kart rides (MOVER_FLAG_CARRIES)
// goes this many slots (64 units) back too, as much as its polygons' far corners
// (mkds_movers.PIECE_EDGE, 300 level units) lie behind their middles: else the cog
// a kart stands on is drawn over its wheels.
#define MOVER_FLOOR_DEPTH_BIAS 4

struct MoverPiece
{
	struct Instance *inst;
	struct MoverPiece *next;
};

static struct MoverPiece *s_moverPieceHead[MOVER_MOST_LISTS];
static struct MoverPiece *s_moverPieceTail[MOVER_MOST_LISTS];
static struct MoverPiece *s_moverPieceFree;
static int s_moverPieceRemaining;

static int Mover_DrawnOnly(const struct Instance *inst)
{
	return inst->instDef->_pad_scale != 0;
}

static void Mover_AddPiece(struct Instance *inst)
{
	const int list = inst->instDef->unk28;

	if ((list < 0) || (list >= MOVER_MOST_LISTS))
	{
		return;
	}
	for (struct MoverPiece *piece = s_moverPieceHead[list]; piece != NULL; piece = piece->next)
	{
		if (piece->inst == inst)
		{
			return;
		}
	}
	if (s_moverPieceRemaining == 0)
	{
		return;
	}

	struct MoverPiece *piece = s_moverPieceFree++;
	s_moverPieceRemaining--;
	piece->inst = inst;
	piece->next = NULL;
	if (s_moverPieceTail[list] == NULL)
	{
		s_moverPieceHead[list] = piece;
	}
	else
	{
		s_moverPieceTail[list]->next = piece;
	}
	s_moverPieceTail[list] = piece;
}

static void Mover_AtOffset(struct Instance *inst, s32 m[3][3], const s32 origin[3])
{
	const SVec3 *off = &inst->instDef->rot;

	for (int row = 0; row < 3; row++)
	{
		inst->matrix.t[row] = origin[row] + ((m[row][0] * off->x + m[row][1] * off->y + m[row][2] * off->z) >> 12);
	}
}

// CTR_DEV_MOVER_POSES=<file>: in frame CTR_DEV_MOVER_POSES_FRAME of the race (default 60),
// each mover instance's list, piece, place, matrix and scale as the renderer gets them,
// for tools/tracks/mover_pose_check.py.
static void Mover_LogPose(int list, int piece, const struct Instance *inst)
{
	const char *path = getenv("CTR_DEV_MOVER_POSES");
	const char *at = getenv("CTR_DEV_MOVER_POSES_FRAME");

	if ((path == NULL) || (GAME_TRACKER->framesInThisLEV != ((at != NULL) ? atoi(at) : 60)))
	{
		return;
	}
	FILE *file = fopen(path, "a");

	if (file != NULL)
	{
		fprintf(file, "%d %d %d %d %d", list, piece, (int)inst->matrix.t[0], (int)inst->matrix.t[1], (int)inst->matrix.t[2]);
		for (int i = 0; i < 9; i++)
		{
			fprintf(file, " %d", inst->matrix.m[i / 3][i % 3]);
		}
		fprintf(file, " %d %d %d %d\n", inst->scale.x, inst->scale.y, inst->scale.z, (inst->flags & HIDE_MODEL) != 0);
		fclose(file);
	}
}

// Keeps where the object is, and puts it and its other pieces where they are drawn.
static void Mover_Place(struct ConvertedMover *mover, struct Instance *inst, s32 m[3][3])
{
	const s32 origin[3] = {inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]};

	Mover_AtOffset(inst, m, origin);
	Mover_LogPose(mover->list, 0, inst);
	if ((mover->list < 0) || (mover->list >= MOVER_MOST_LISTS))
	{
		return;
	}
	int i = 1;
	for (struct MoverPiece *entry = s_moverPieceHead[mover->list]; entry != NULL; entry = entry->next)
	{
		struct Instance *piece = entry->inst;

		const s32 kind = piece->instDef->_pad_scale;

		if ((kind == MOVER_PIECE_WHEEL) || (kind >= MOVER_PIECE_TURNS) || (kind <= -MOVER_PIECE_TURNS))
		{
			// a vehicle's wheel turns about its axle as the vehicle goes, at one rate
			const s32 ms = (s32)mover->timeMS;
			const s32 rate = (kind == MOVER_PIECE_WHEEL) ? MOVER_WHEEL_TURN : kind * MOVER_PIECE_TURN_UNIT;
			s32 wheel[3][3], turn[3][3];

			Mover_AxisTurn(turn, 0, (s32)(((ms / 1000) * rate + (ms % 1000) * rate / 1000) & 0xfff));
			Mover_Multiply(wheel, m, turn);
			Mover_Store(piece, wheel);
		}
		else
		{
			memcpy(piece->matrix.m, inst->matrix.m, sizeof(piece->matrix.m));
		}
		Mover_AtOffset(piece, m, origin);
		piece->flags = (piece->flags & ~HIDE_MODEL) | (inst->flags & HIDE_MODEL);
		piece->scale = inst->scale;
		piece->depthBiasNormal = inst->depthBiasNormal;
		Mover_LogPose(mover->list, i++, piece);
	}
}

// tools/tracks/mover_view.py and mover_sheet.py: what waits or hides is brought out and held.
static int Mover_DevHeld(void)
{
	return (getenv("CTR_DEV_MOVERS_ONLY") != NULL) || (getenv("CTR_DEV_MOVERS_HELD") != NULL);
}

// The lap the race has reached, from 1, by its leading kart; 0 before the lights go
// green, so what waits for lap 1 (Waluigi Pinball's balls) counts its delay from the
// start. Counted from the load, the countdown put the rail ball 9000 units ahead of
// the karts, faster than them, never seen (docs/TRACK-CONVERTER.md).
static int Mover_RaceLap(void)
{
	int lap = 0;

	if (GAME_TRACKER->trafficLightsTimer > 0)
	{
		return 0;
	}

	for (int i = 0; i < 8; i++)
	{
		const struct Driver *driver = GAME_TRACKER->drivers[i];

		if ((driver != NULL) && (driver->lapIndex > lap))
		{
			lap = driver->lapIndex;
		}
	}
	return lap + 1;
}

static int Mover_GateOpen(const struct ConvertedMover *mover, const SVec3 *gate, const SVec3 *records)
{
	// tools/tracks/ram_check.py: what waits for a lap or a kart runs at once, and on
	if (Mover_DevHeld() || (getenv("CTR_DEV_MOVERS_OPEN") != NULL))
	{
		return 1;
	}
	if (Mover_RaceLap() < gate[0].z + mover->direction * records[2].y)
	{
		return 0;
	}
	if (gate[0].y == 0)
	{
		return 1;
	}

	for (int i = 0; i < 8; i++)
	{
		const struct Driver *driver = GAME_TRACKER->drivers[i];

		if (driver != NULL)
		{
			const float dx = (float)driver->instSelf->matrix.t[0] - gate[1].x;
			const float dz = (float)driver->instSelf->matrix.t[2] - gate[1].z;

			if (dx * dx + dz * dz < (float)gate[0].y * gate[0].y)
			{
				return 1;
			}
		}
	}
	return 0;
}

// Runs the clock on, held at any gate not open yet. mover->segment is the next gate,
// mover->direction how many times the keys have come round.
static u32 Mover_KeyClock(struct ConvertedMover *mover, const SVec3 *records, int count, int *held)
{
	const SVec3 *gates = &records[MOVER_RECORD_GATES];
	const int numGates = records[MOVER_RECORD_POINTS].z;
	const u32 step = records[0].y;
	const u32 restart = (u32)records[2].x * step;
	const u32 last = (u32)(count - 1) * step;

	while (mover->segment < numGates)
	{
		const SVec3 *gate = &gates[2 * mover->segment];
		const u32 at = (u32)gate[0].x * step;

		if (mover->timeMS < at)
		{
			break;
		}
		if (!Mover_GateOpen(mover, gate, records))
		{
			mover->timeMS = at; // it waits here
			*held = 1;
			return at;
		}
		mover->segment++;
	}

	if (mover->timeMS >= last)
	{
		mover->timeMS = restart + mover->timeMS - last;
		mover->direction++;
		mover->segment = 0;
		while ((mover->segment < numGates) && ((u32)gates[2 * mover->segment].x * step < restart))
		{
			mover->segment++;
		}
	}
	return mover->timeMS;
}

// -> whether it is not there just now.
static int Mover_FollowKeys(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records, s32 m[3][3], s32 dt)
{
	const int numGates = records[MOVER_RECORD_POINTS].z;
	const SVec3 *keys = &records[MOVER_RECORD_GATES + 2 * numGates];
	const int flags = (u16)records[0].z;
	const int count = (PSX_GET(GAME_TRACKER->level1->ptrSpawnType2)[mover->list].numCoords - MOVER_RECORD_GATES - 2 * numGates) / ((flags & MOVER_FLAG_ANIM_KEYS) ? 2 : 1);
	const u32 step = records[0].y;
	int held = 0;
	const u32 clock = Mover_KeyClock(mover, records, count, &held);
	const u32 key = clock / step;
	const SVec3 *from = &keys[key];
	const SVec3 *next = &keys[(key + 1 < (u32)count) ? (key + 1) : key];
	const SVec3 *to = (next->y == MOVER_KEY_HIDDEN) ? from : next;
	const float part = (float)(clock % step) / step;
	const float dx = (float)to->x - from->x, dy = (float)to->y - from->y, dz = (float)to->z - from->z;
	const float flat = sqrtf(dx * dx + dz * dz);
	const u32 loop = Mover_AnimLoop(inst);
	const SVec3 *growth = &records[MOVER_RECORD_POINTS];
	const s32 dropKey = (growth->x == 0 && growth->y > 0) ? growth->y : MOVER_DROP_KEY;

	Mover_Base(records, m);
	if ((flags & MOVER_FLAG_ANIM_KEYS) && (loop != 0))
	{
		const u32 at = (u16)keys[count + key].x % loop;
		const u32 ahead = ((u16)keys[count + ((to == from) ? key : key + 1)].x + loop - at) % loop;

		if (held && (from->y != MOVER_KEY_HIDDEN))
		{
			mover->heldMS += dt;
		}
		inst->animIndex = 0;
		inst->animFrame = (s16)((at + (u32)(ahead * part) + mover->heldMS * 60 / 1000) % loop);
	}
	if (flags & MOVER_FLAG_ANIM_KEYS)
	{
		mover->patternStep = (u16)keys[count + key].y;
		const s32 startRoll = keys[count + key].z;
		const s32 endRoll = keys[count + ((to == from) ? key : key + 1)].z;
		if ((startRoll != 0) || (endRoll != 0))
		{
			s32 roll[3][3];
			Mover_AxisTurn(roll, 2, (s32)(startRoll + (endRoll - startRoll) * part) & 0xfff);
			Mover_Multiply(m, m, roll);
		}
	}
	if (from->y == MOVER_KEY_HIDDEN)
	{
		inst->flags |= HIDE_MODEL;
		if (Mover_DevHeld())
		{
			mover->timeMS += step * 16; // on to where it shows
		}
		return 1;
	}

	if (Mover_DevHeld())
	{
		mover->timeMS -= dt; // it stays where it shows, to be looked at
	}

	inst->flags &= ~HIDE_MODEL;
	inst->matrix.t[0] = (s32)(from->x + dx * part);
	inst->matrix.t[1] = (s32)(from->y + dy * part);
	inst->matrix.t[2] = (s32)(from->z + dz * part);
	mover->harmless = (flags & MOVER_FLAG_DROPS) && (dy > -dropKey);
	if (flat > 0)
	{
		Mover_Face(mover, flags, m, dx / flat, dz / flat, dt);
	}
	Mover_Roll(mover, records, flags, m, sqrtf(dx * dx + dy * dy + dz * dz) * dt / step);
	if (growth->x == 0 && growth->y != 0 && !(flags & (MOVER_FLAG_DROPS | MOVER_FLAG_FACE_PATH | MOVER_FLAG_ROLL)))
	{
		s32 yaw[3][3];
		mover->along = fmodf(mover->along + growth->y * dt / 1000.0f, 4096.0f);
		Mover_AxisTurn(yaw, 1, (s32)mover->along & 0xfff);
		Mover_Multiply(m, m, yaw);
	}

	if (records[MOVER_RECORD_POINTS].x != 0)
	{
		const u32 from_start = (u32)records[2].x * step;
		const s32 ran = (clock > from_start) ? (s32)(clock - from_start) : 0;
		s32 share = MOVER_SCALE_ONE + records[MOVER_RECORD_POINTS].x * ran / 1000;

		if (share > records[MOVER_RECORD_POINTS].y)
		{
			share = records[MOVER_RECORD_POINTS].y;
		}
		mover->hitShare = share;
		inst->scale.x = (s16)((inst->instDef->scale.x * share) >> 12);
		inst->scale.y = (s16)((inst->instDef->scale.y * share) >> 12);
		inst->scale.z = (s16)((inst->instDef->scale.z * share) >> 12);
	}
	return 0;
}

// CTR_DEV_MOVER_LOG: which kinds of mover hit a kart.
// "<what> <kind> <list> <kart> <x> <y> <z>": the kart's place when the object hit it
// ("hit") or pushed it out of its box ("push", each frame it does).
static void Mover_LogHit(const struct ConvertedMover *mover, const SVec3 *records, int kart, const struct Driver *driver, const char *what)
{
	const char *path = getenv("CTR_DEV_MOVER_LOG");
	FILE *file = (path != NULL) ? fopen(path, "a") : NULL;

	if (file != NULL)
	{
		fprintf(file, "%s %d %d %d %d %d %d\n", what, records[0].x, mover->list, kart, (int)driver->instSelf->matrix.t[0], (int)driver->instSelf->matrix.t[1],
		        (int)driver->instSelf->matrix.t[2]);
		fclose(file);
	}
}

// Out of a solid mover's box, along whichever level axis of it is the shortest way.
static void Mover_PushOut(struct Driver *driver, s32 m[3][3], const s32 local[3], const s32 half[3])
{
	int best = -1;
	s32 shortest = 0x7fffffff, push = 0;

	for (int axis = 0; axis < 3; axis++)
	{
		const s32 way = (local[axis] >= 0) ? (half[axis] - local[axis]) : (-half[axis] - local[axis]);
		const s32 length = (way >= 0) ? way : -way;

		if ((abs(m[1][axis]) < MOVER_LEVEL_AXIS) && (length < shortest))
		{
			best = axis;
			shortest = length;
			push = way;
		}
	}

	if (best >= 0)
	{
		const s32 dx = ((push * m[0][best]) >> 12) << 8, dz = ((push * m[2][best]) >> 12) << 8;

		// a player's kart through its sweep, as Mover_Carry does: written straight to the
		// position, a push up a slope (driving into Waluigi Pinball's bumpers)
		// put the kart under the ground, and it fell through the course
		if (driver->actionsFlagSet & ACTION_BOT)
		{
			driver->posCurr.x += dx;
			driver->posCurr.z += dz;
		}
		else
		{
			COLL_MOVED_AddCarry(driver, dx, 0, dz);
		}
	}
}

static int s_moverGraceUntil[8];

// Whether a kart is still let through after a hit. The level's frame count starts
// again with each race (and a loaded state may take it back), so a grace that ends
// further off than one grace from now belongs to another race and is over.
static int Mover_InGrace(int driver)
{
	const int left = s_moverGraceUntil[driver] - GAME_TRACKER->framesInThisLEV;

	if (left > MOVER_HIT_GRACE)
	{
		s_moverGraceUntil[driver] = 0;
		return 0;
	}
	return left > 0;
}

// 0 to 65535, a mover's own on this frame: rand() gives 15 bits, and the movers' threads
// draw it in no order that makes parts of one object differ.
static u32 Mover_Random(const struct ConvertedMover *mover, u32 salt)
{
	u32 x = (u32)mover->list * 0x9e3779b9u ^ (u32)GAME_TRACKER->framesInThisLEV * 0x85ebca6bu ^ salt * 0xc2b2ae35u;

	x ^= x >> 15;
	x *= 0x2c1b3c6du;
	x ^= x >> 12;
	return (x >> 8) & 0xffff;
}

// A kart with the mask, CTR's Star, strikes what MKDS lets a Star kart strike
// (docs/TRACK-CONVERTER.md#movers): each plays its own struck reaction, read in the
// game's code, over what it does anyway. Its numbers are the game's, in world units
// and ticks (60 a second); MOVER_LEV_X3 level units are three world units.
enum
{
	MOVER_STRUCK_NONE,
	MOVER_STRUCK_SPIN_AWAY,  // a Thwomp spins about its height, slowing, until it faces its way again
	MOVER_STRUCK_FLIP,       // a Chain Chomp hops up on its back and turns over again, and runs on
	MOVER_STRUCK_FLIP_LIE,   // a staked one too, and lies there 120 ticks
	MOVER_STRUCK_FLY_OFF,    // a sun's flare rises, spirals down and is gone
	MOVER_STRUCK_FALL,       // a Bullet Bill drops
	MOVER_STRUCK_POP,        // a Goomba swells, shrinks away, and springs back 300 ticks later
	MOVER_STRUCK_BREAK,      // a rock or snowball breaks, a fire plant's shot goes out: back with its next run
	MOVER_STRUCK_TUMBLE,     // a car flies up turning over, and lands on its path
	MOVER_STRUCK_KNOCK,      // a Cheep Cheep is knocked aside spinning, and is back 300 ticks after it lands
	MOVER_STRUCK_KNOCK_GONE, // a piranha plant is too, for good
	MOVER_STRUCK_KNOCK_CRAB, // a crab falls away, and starts its path again 300 ticks later
	MOVER_STRUCK_BURST,      // a snowman bursts and builds itself again
	MOVER_STRUCK_BURST_HEAD, // its head, after its body
	MOVER_STRUCK_BOUNCE,     // an iron ball bounces, and rolls on
	MOVER_STRUCK_TOUCHED,    // any kart's touch, not only a Star's (Mover_Touched): a moving tree shakes, a Monty Mole is flung

	MOVER_LEV_X3 = 16,     // level units in three world units (tools/tracks: 64 a world unit, scaled 1/12)
	MOVER_STAR_SOUND = 0x71,
	MOVER_STRUCK_RESPAWN = 300,
	MOVER_BURST_FALL = 70,  // the head's flight: up at 8 from 15.2, 0.25 down a tick, down at 6 at most
	MOVER_BURST_WAIT = 354,
	MOVER_BURST_GROW = 64,
	MOVER_BURST_HEAD_AFTER = 10,
	MOLE_FLUNG = 4,         // world units a tick up, then 0.25 down a tick
	MOLE_SPIN = 0x400,      // 65536ths of a turn a tick
	MOLE_DEPTH = 17,        // world units under where it was flung: back in its hole
	MOLE_DAZED = 1,         // its texture pattern's step while flung: choropu.nsbtp's dazed face
	TREE_SHAKE_TICKS = 30,  // a moving tree's animation runs a frame a tick faster this long after a touch
};

struct MoverStruck
{
	s32 kind;
	s32 ticks;       // since it was struck
	s32 ms;          // what is left of a tick
	s32 cycle;       // the keys' round, or the path's segment, when it was struck
	s32 at[3];       // where it was struck, level units
	float pos[3];    // a flight's place from there, world units
	float vel[3];    // world units a tick
	float spin;      // 65536ths of a turn a tick
	s32 angle;       // 65536ths of a turn
	float axis[3];   // a car's turn
	float scale;     // 1 is its size
	float scaleVel;
	s32 stage;
	s32 gone;        // hidden for good
};

static struct MoverStruck s_moverStruck[MOVER_MOST_LISTS];

static int Mover_StrikeKind(const SVec3 *records)
{
	return ((u16)records[0].z & MOVER_STRIKE_MASK) >> MOVER_STRIKE_SHIFT;
}

// The kart's sideways way, towards the object, and its velocity, world units a tick;
// -> which side of the kart it is on, 1 its right.
static float Mover_StrikeWay(const struct Driver *driver, const struct Instance *inst, float side[3], float kartVel[3])
{
	const float fx = MATH_Sin(driver->angle & 0xfff) / 4096.0f, fz = MATH_Cos(driver->angle & 0xfff) / 4096.0f;
	const float dx = (float)(inst->matrix.t[0] - driver->instSelf->matrix.t[0]), dz = (float)(inst->matrix.t[2] - driver->instSelf->matrix.t[2]);
	const float way = (dx * fz - dz * fx >= 0) ? 1.0f : -1.0f;
	const s32 frameMS = (GAME_TRACKER->elapsedTimeMS > 0) ? GAME_TRACKER->elapsedTimeMS : 33;

	side[0] = fz * way;
	side[1] = 0;
	side[2] = -fx * way;
	// posCurr is level units * 256; a tick is 1000/60 ms
	kartVel[0] = (float)(driver->posCurr.x - driver->posPrev.x) / 256.0f * 3 / MOVER_LEV_X3 * (1000.0f / 60) / frameMS;
	kartVel[1] = 0;
	kartVel[2] = (float)(driver->posCurr.z - driver->posPrev.z) / 256.0f * 3 / MOVER_LEV_X3 * (1000.0f / 60) / frameMS;
	return way;
}

static void Mover_Strike(struct ConvertedMover *mover, struct Instance *inst, const SVec3 *records, const struct Driver *driver)
{
	struct MoverStruck *s = &s_moverStruck[mover->list];
	const int kind = Mover_StrikeKind(records);
	float side[3], kartVel[3], way;

	if ((kind == MOVER_STRUCK_NONE) || (kind == MOVER_STRUCK_BURST_HEAD) || (kind == MOVER_STRUCK_TOUCHED) || (s->kind != MOVER_STRUCK_NONE) || s->gone)
	{
		return;
	}
	way = Mover_StrikeWay(driver, inst, side, kartVel);
	memset(s, 0, sizeof(*s));
	s->kind = kind;
	s->scale = 1;
	s->cycle = (records[0].x == MOVER_KEYS) ? mover->direction : mover->segment;
	s->at[0] = inst->matrix.t[0];
	s->at[1] = inst->matrix.t[1];
	s->at[2] = inst->matrix.t[2];

	switch (kind)
	{
	case MOVER_STRUCK_SPIN_AWAY:
		s->spin = 7000.0f * way; // its way round from the kart's side
		break;
	case MOVER_STRUCK_FLIP:
	case MOVER_STRUCK_FLIP_LIE:
		s->vel[1] = 8;
		break;
	case MOVER_STRUCK_FLY_OFF:
		s->vel[1] = 3;
		break;
	case MOVER_STRUCK_TUMBLE:
	{
		// it flies away from the kart, turning about that way
		const float fx = MATH_Sin(driver->angle & 0xfff) / 4096.0f, fz = MATH_Cos(driver->angle & 0xfff) / 4096.0f;
		const float ax = side[0] * 2 + fx, az = side[2] * 2 + fz, ay = 2.0f;
		const float size = sqrtf(ax * ax + ay * ay + az * az);

		s->axis[0] = ax / size;
		s->axis[1] = ay / size;
		s->axis[2] = az / size;
		s->vel[1] = 7;
		s->spin = 900;
		break;
	}
	case MOVER_STRUCK_KNOCK:
	case MOVER_STRUCK_KNOCK_GONE:
	case MOVER_STRUCK_KNOCK_CRAB:
		for (int i = 0; i < 3; i += 2)
		{
			s->vel[i] = side[i] * 1.5f + kartVel[i] / 2;
		}
		s->vel[1] = 4;
		s->spin = (kind == MOVER_STRUCK_KNOCK) ? 0x400 : (kind == MOVER_STRUCK_KNOCK_GONE) ? 0x800 : 0x71c;
		s->spin *= way;
		break;
	case MOVER_STRUCK_BOUNCE:
		s->vel[1] = 10;
		break;
	case MOVER_STRUCK_BURST:
		s->scale = 0;
		break;
	}

	if ((driver->actionsFlagSet & (ACTION_MASK_WEAPON | ACTION_BOT)) == ACTION_MASK_WEAPON)
	{
		OtherFX_Play_Echo(MOVER_STAR_SOUND, 1, (driver->actionsFlagSet & ACTION_ENGINE_ECHO) != 0);
	}
}

// One tick of a struck reaction; -> 0 when it is over.
static int Mover_StruckTick(struct MoverStruck *s, struct ConvertedMover *mover)
{
	const int t = ++s->ticks;

	switch (s->kind)
	{
	case MOVER_STRUCK_SPIN_AWAY:
	{
		const s32 before = s->angle & 0xffff;
		s32 after;

		if (fabsf(s->spin) > 1000)
		{
			s->spin *= 0xfa00 / 65536.0f;
		}
		s->angle += (s32)s->spin;
		after = s->angle & 0xffff;
		// slowed, it stops as it comes round to face its way again
		if ((fabsf(s->spin) <= 1000) && ((s->spin > 0) ? (after < before) : (after > before)))
		{
			s->angle = 0;
			return 0;
		}
		return 1;
	}

	case MOVER_STRUCK_FLIP:
	case MOVER_STRUCK_FLIP_LIE:
		if (s->stage == 0)
		{
			s->pos[1] += s->vel[1];
			s->vel[1] -= (t <= 40) ? 0.4f : 0.25f;
			if (s->pos[1] <= 0)
			{
				s->pos[1] = 0;
				s->stage = 1;
			}
		}
		s->angle = (t * 0x200 < 0x3000) ? (s32)(0xd000 + t * 0x200) : 0;
		return (s->stage == 0) || ((s->kind == MOVER_STRUCK_FLIP_LIE) && (t < 120));

	case MOVER_STRUCK_FLY_OFF:
		if (t > 360)
		{
			s->gone = 1; // until its keys bring the next flare
			return 1;
		}
		s->vel[1] -= 0.05f;
		if (s->vel[1] < -2)
		{
			s->vel[1] = -2;
		}
		if (s->vel[1] < 0)
		{
			// it spirals down, turning 20 degrees a tick
			if (s->stage == 0)
			{
				s->angle = (s32)Mover_Random(mover, 1);
				s->stage = 1;
			}
			s->angle += 0xe39;
			s->pos[0] += 2 * MATH_Sin((s->angle >> 4) & 0xfff) / 4096.0f;
			s->pos[2] += 2 * MATH_Cos((s->angle >> 4) & 0xfff) / 4096.0f;
		}
		s->pos[1] += s->vel[1];
		return 1;

	case MOVER_STRUCK_FALL:
		s->vel[1] -= 0.25f;
		s->pos[1] += s->vel[1];
		if (s->pos[1] < -400)
		{
			s->gone = 1; // until it is fired again
		}
		return 1;

	case MOVER_STRUCK_POP:
		if (s->stage == 0)
		{
			s->scale *= 1.15f;
			s->stage = s->scale > 1.5f;
		}
		else if (s->stage == 1)
		{
			s->scale *= 0.85f;
			if (s->scale < 0.2f)
			{
				s->scale = 0;
				s->stage = 2;
				s->ticks = 0;
			}
		}
		else if (s->stage == 2)
		{
			if (t >= MOVER_STRUCK_RESPAWN)
			{
				s->stage = 3;
				s->ticks = 0;
			}
		}
		else
		{
			s->scaleVel += (1 - s->scale) / 8;
			s->scaleVel *= 0.85f;
			s->scale += s->scaleVel;
			return t < 60;
		}
		return 1;

	case MOVER_STRUCK_BREAK:
		s->gone = 1; // until its next run
		return 1;

	case MOVER_STRUCK_TUMBLE:
		s->angle += (s32)s->spin;
		if (s->stage < 2)
		{
			s->pos[1] += s->vel[1];
			s->vel[1] -= 0.35f;
			if (s->pos[1] <= 0)
			{
				s->pos[1] = 0;
				s->stage++;
				s->vel[1] = (s->stage == 1) ? -s->vel[1] * 0.075f : 0;
				s->spin = (s->stage == 1) ? -800.0f : -600.0f; // it turns back as it lands
				s->ticks = 0;
			}
			return 1;
		}
		// then 15 ticks at that, and on at 150 until it stands as it was
		if (t > 15)
		{
			const s32 left = s->angle & 0xffff;

			s->spin = -150;
			if ((left > 0) && (left <= 150))
			{
				s->angle = 0;
				return 0;
			}
		}
		return 1;

	case MOVER_STRUCK_KNOCK:
	case MOVER_STRUCK_KNOCK_GONE:
	case MOVER_STRUCK_KNOCK_CRAB:
		if (s->stage == 0)
		{
			const float floor = (s->kind == MOVER_STRUCK_KNOCK) ? -30.0f : (s->kind == MOVER_STRUCK_KNOCK_GONE) ? -24.0f : -1e9f;

			s->angle += (s32)s->spin;
			s->vel[1] -= 0.25f;
			for (int i = 0; i < 3; i++)
			{
				s->pos[i] += s->vel[i];
			}
			if ((s->kind == MOVER_STRUCK_KNOCK_CRAB) ? (t >= MOVER_STRUCK_RESPAWN) : (s->pos[1] < floor))
			{
				s->stage = 1;
				s->ticks = 0;
				if (s->kind == MOVER_STRUCK_KNOCK_GONE)
				{
					s->gone = 1;
				}
				if (s->kind == MOVER_STRUCK_KNOCK_CRAB)
				{
					// it starts its path again
					mover->segment = 0;
					mover->along = 0;
					mover->direction = 1;
					return 0;
				}
			}
			return 1;
		}
		return (s->kind == MOVER_STRUCK_KNOCK_GONE) || (t < MOVER_STRUCK_RESPAWN);

	case MOVER_STRUCK_BURST:
		if (t <= MOVER_BURST_FALL + MOVER_BURST_WAIT)
		{
			return 1;
		}
		s->scale = (float)(t - MOVER_BURST_FALL - MOVER_BURST_WAIT) / MOVER_BURST_GROW;
		if (s->scale >= 1)
		{
			s->scale = 1;
		}
		// whole when its head is
		return t < MOVER_BURST_FALL + MOVER_BURST_WAIT + MOVER_BURST_GROW + MOVER_BURST_HEAD_AFTER + MOVER_BURST_GROW;

	case MOVER_STRUCK_TOUCHED:
		// a Monty Mole flung (0x20e329c): straight up, turning, down into its hole, and
		// gone until its next run
		s->angle += (s32)s->spin;
		s->vel[1] -= 0.25f;
		s->pos[1] += s->vel[1];
		if (s->pos[1] < -MOLE_DEPTH)
		{
			s->gone = 1;
		}
		return 1;

	case MOVER_STRUCK_BOUNCE:
		s->pos[1] += s->vel[1];
		s->vel[1] -= 1;
		if (s->pos[1] <= 0)
		{
			s->pos[1] = 0;
			s->vel[1] = -s->vel[1] / 2;
			return s->vel[1] >= 1;
		}
		return 1;
	}
	return 0;
}

// A snowman's head: the body it stands on, a burst list at its place.
static const struct MoverStruck *Mover_HeadsBody(const struct ConvertedMover *mover)
{
	const int numLists = GAME_TRACKER->level1->numSpawnType2;

	for (int list = 0; (list < numLists) && (list < MOVER_MOST_LISTS); list++)
	{
		const SVec3 *records = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2)[list].coords.positions);

		if ((Mover_StrikeKind(records) == MOVER_STRUCK_BURST) && (s_moverAt[list][0] == mover->homeX) && (s_moverAt[list][2] == mover->homeZ))
		{
			return &s_moverStruck[list];
		}
	}
	return NULL;
}

// What a struck reaction does to it this frame, after its own motion: where it is, how
// it is turned and how large, and whether it is there. -> whether it hits nothing now.
static int Mover_Struck(struct ConvertedMover *mover, struct Instance *inst, const SVec3 *records, s32 m[3][3], s32 dt, int *hidden)
{
	struct MoverStruck *s = &s_moverStruck[mover->list];
	s32 turn[3][3];

	if (Mover_StrikeKind(records) == MOVER_STRUCK_BURST_HEAD)
	{
		const struct MoverStruck *body = Mover_HeadsBody(mover);
		const s32 grow = MOVER_BURST_FALL + MOVER_BURST_WAIT + MOVER_BURST_GROW + MOVER_BURST_HEAD_AFTER;
		float share;

		if ((body == NULL) || (body->kind != MOVER_STRUCK_BURST))
		{
			inst->scale = inst->instDef->scale;
			return 0;
		}
		share = (body->ticks <= grow) ? 0 : (float)(body->ticks - grow) / MOVER_BURST_GROW;
		inst->scale.x = (s16)(inst->instDef->scale.x * share);
		inst->scale.y = (s16)(inst->instDef->scale.y * share);
		inst->scale.z = (s16)(inst->instDef->scale.z * share);
		if (share <= 0)
		{
			*hidden = 1;
			inst->flags |= HIDE_MODEL;
		}
		return 1;
	}

	if (s->kind == MOVER_STRUCK_NONE)
	{
		return 0;
	}

	// a reaction that waits for its next run ends with that run
	if (s->gone && (s->kind != MOVER_STRUCK_KNOCK_GONE))
	{
		const s32 cycle = (records[0].x == MOVER_KEYS) ? mover->direction : mover->segment;
		const int again = (records[0].x == MOVER_KEYS) ? (cycle != s->cycle) || *hidden : (cycle < s->cycle);

		s->cycle = cycle;
		if (again)
		{
			if (s->kind == MOVER_STRUCK_TOUCHED)
			{
				mover->patternStep = 0; // its own face again
			}
			s->kind = MOVER_STRUCK_NONE;
			s->gone = 0;
			return 0;
		}
	}

	s->ms += dt * 60;
	while (s->ms >= 1000)
	{
		s->ms -= 1000;
		if (!Mover_StruckTick(s, mover))
		{
			s->kind = MOVER_STRUCK_NONE;
			inst->scale = inst->instDef->scale;
			return 0;
		}
	}

	if (s->gone)
	{
		*hidden = 1;
		inst->flags |= HIDE_MODEL;
		return 1;
	}

	switch (s->kind)
	{
	case MOVER_STRUCK_SPIN_AWAY:
		Mover_AxisTurn(turn, 1, (s->angle >> 4) & 0xfff);
		Mover_Multiply(m, m, turn);
		break;

	case MOVER_STRUCK_FLIP:
	case MOVER_STRUCK_FLIP_LIE:
		inst->matrix.t[1] += (s32)(s->pos[1] * MOVER_LEV_X3 / 3);
		Mover_AxisTurn(turn, 0, (s->angle >> 4) & 0xfff);
		Mover_Multiply(m, m, turn);
		break;

	case MOVER_STRUCK_TOUCHED:
		mover->patternStep = MOLE_DAZED;
		// fall through - it flies from where it was flung
	case MOVER_STRUCK_FLY_OFF:
	case MOVER_STRUCK_KNOCK:
	case MOVER_STRUCK_KNOCK_GONE:
	case MOVER_STRUCK_KNOCK_CRAB:
		if (s->stage != 0 && s->kind != MOVER_STRUCK_FLY_OFF)
		{
			*hidden = 1;
			inst->flags |= HIDE_MODEL; // away until it comes back
			return 1;
		}
		// it flies from where it was struck, whatever its own motion does
		for (int i = 0; i < 3; i++)
		{
			inst->matrix.t[i] = s->at[i] + (s32)(s->pos[i] * MOVER_LEV_X3 / 3);
		}
		Mover_AxisTurn(turn, 1, (s->angle >> 4) & 0xfff);
		Mover_Multiply(m, m, turn);
		break;

	case MOVER_STRUCK_FALL:
	case MOVER_STRUCK_BOUNCE:
		inst->matrix.t[1] += (s32)(s->pos[1] * MOVER_LEV_X3 / 3);
		break;

	case MOVER_STRUCK_TUMBLE:
	{
		// turned about its way off, in the world's axes (Rodrigues)
		const float a = (float)(s->angle & 0xffff) * 6.2831853f / 65536.0f, c = cosf(a), sn = sinf(a), k = 1 - c;
		const float *u = s->axis;
		s32 r[3][3];

		r[0][0] = (s32)((c + u[0] * u[0] * k) * 4096);
		r[0][1] = (s32)((u[0] * u[1] * k - u[2] * sn) * 4096);
		r[0][2] = (s32)((u[0] * u[2] * k + u[1] * sn) * 4096);
		r[1][0] = (s32)((u[1] * u[0] * k + u[2] * sn) * 4096);
		r[1][1] = (s32)((c + u[1] * u[1] * k) * 4096);
		r[1][2] = (s32)((u[1] * u[2] * k - u[0] * sn) * 4096);
		r[2][0] = (s32)((u[2] * u[0] * k - u[1] * sn) * 4096);
		r[2][1] = (s32)((u[2] * u[1] * k + u[0] * sn) * 4096);
		r[2][2] = (s32)((c + u[2] * u[2] * k) * 4096);
		Mover_Multiply(m, r, m);
		inst->matrix.t[1] += (s32)(s->pos[1] * MOVER_LEV_X3 / 3);
		break;
	}

	case MOVER_STRUCK_POP:
	case MOVER_STRUCK_BURST:
		inst->scale.x = (s16)(inst->instDef->scale.x * s->scale);
		inst->scale.y = (s16)(inst->instDef->scale.y * s->scale);
		inst->scale.z = (s16)(inst->instDef->scale.z * s->scale);
		if (s->scale <= 0)
		{
			*hidden = 1;
			inst->flags |= HIDE_MODEL;
		}
		break;
	}

	// the iron ball keeps rolling into karts; the rest hit nothing until they are themselves again
	return s->kind != MOVER_STRUCK_BOUNCE;
}

// Whether a reaction holds its own motion meanwhile: a Goomba and a crab stand, a staked
// Chomp lies, a snowman rebuilds where it is.
static int Mover_StruckHolds(const struct ConvertedMover *mover)
{
	const struct MoverStruck *s = &s_moverStruck[mover->list];

	return (s->kind == MOVER_STRUCK_POP) || (s->kind == MOVER_STRUCK_KNOCK_CRAB) || ((s->kind == MOVER_STRUCK_FLIP_LIE) && (s->stage == 1));
}

// A Pokey sways, MKDS's 0x1b2 (0x20a74dc): each of its parts tilts about the object's own
// z by 10 degrees times the sine of its phase, which goes on 4 degrees a tick, each part
// starting 20 ticks after the one under it. A part turns on the top of the one under it,
// so each tilt carries the parts above it. A hit (0x20a7f64) runs every phase at 16
// degrees a tick for 60 ticks, then 1 degree a tick slower down to 5, and back to 4.
// The sway record, a part's last: its part, from the bottom, and how far over the part
// under it the first part above the bottom stands, and every one after it, level units.
enum
{
	SWAY_PARTS = 4,
	SWAY_DELAY = 20,          // ticks, a part over the one under it
	SWAY_SPEED = 0x2d8,       // 65536ths of a turn a tick
	SWAY_HIT_SPEED = 0xb61,
	SWAY_EASE = 0xb6,
	SWAY_EASED = 0x38e,
	SWAY_PEAK = 0x71c,
	SWAY_HIT_TICKS = 60,
	SWAY_FLY_UP = 4,          // world units a tick: a struck Pokey's parts fly up
	SWAY_FLY_OUT = 2,         // and out, each its own way
	SWAY_FLY_SPIN = 0xaab,    // 65536ths of a turn a tick, either way
	SWAY_FLY_GONE = 150,      // world units under where it flew from: under the ground, gone
};

struct MoverSway
{
	u32 tickMS60;  // ms times 60 not yet a tick
	u16 phase, speed;
	s16 delay, angle; // angle: 4096ths of a turn
	s16 hitTicks;     // the bottom part's: what is left of a hit's faster sway
	s16 started;
	s16 broken;       // the bottom part's: a kart with the mask has struck it
	s16 flying;       // this part flies off
	s32 from[3];      // where it flew from, level units
	s32 flyAngle;     // 65536ths of a turn about the object's z
	s32 spin;
	float pos[3], vel[3]; // world units, and a tick
};

static struct MoverSway s_moverSway[MOVER_MOST_LISTS];

static const SVec3 *Mover_SwayRecord(const struct ConvertedMover *mover)
{
	return &Mover_Records(mover)[PSX_GET(GAME_TRACKER->level1->ptrSpawnType2)[mover->list].numCoords - 1];
}

static int Mover_SwayBottom(const struct ConvertedMover *mover)
{
	const int bottom = mover->list - Mover_SwayRecord(mover)->x;

	return ((bottom >= 0) && (mover->list < MOVER_MOST_LISTS)) ? bottom : -1;
}

static void Mover_SwayFly(struct Instance *inst, struct MoverSway *own, s32 m[3][3], s32 dt);

static void Mover_Sway(struct Instance *inst, struct ConvertedMover *mover, s32 m[3][3], s32 dt)
{
	const SVec3 *record = Mover_SwayRecord(mover);
	const int part = record->x, bottom = Mover_SwayBottom(mover);
	struct MoverSway *own;
	s32 angle = 0, back[3][3], turn[3][3], w[3][3];

	if (bottom < 0)
	{
		return;
	}
	own = &s_moverSway[mover->list];
	mover->harmless = s_moverSway[bottom].broken;
	if (own->flying)
	{
		Mover_SwayFly(inst, own, m, dt);
		return;
	}
	if (!own->started)
	{
		own->started = 1;
		own->speed = SWAY_SPEED;
		own->delay = (s16)(SWAY_DELAY * part);
	}
	for (own->tickMS60 += (u32)dt * 60; own->tickMS60 >= 1000; own->tickMS60 -= 1000)
	{
		struct MoverSway *base = &s_moverSway[bottom];

		if (base->hitTicks > 0)
		{
			own->speed = SWAY_HIT_SPEED;
		}
		else
		{
			own->speed = (own->speed > SWAY_EASED) ? (u16)(own->speed - SWAY_EASE) : SWAY_SPEED;
		}
		if (own->delay > 0)
		{
			own->delay--;
		}
		else
		{
			own->phase = (u16)(own->phase + own->speed);
			own->angle = (s16)((SWAY_PEAK * MATH_Sin(own->phase >> 4)) >> 12 >> 4);
		}
		if ((part == 0) && (base->hitTicks > 0))
		{
			base->hitTicks--;
		}
	}

	// where the part would stand unswayed, less each gap under it, plus that gap turned
	// by every tilt under and at it, in the mover's own axes
	for (int k = 0; k < 3; k++)
	{
		for (int j = 0; j < 3; j++)
		{
			back[k][j] = m[j][k];
		}
	}
	for (int j = 0; j <= part; j++)
	{
		const s32 gap = (j == 1) ? record->y : record->z;
		s32 up[3], turned[3];

		angle += s_moverSway[bottom + j].angle;
		if (j == 0)
		{
			continue;
		}
		Mover_AxisTurn(turn, 2, angle & 0xfff);
		Mover_Multiply(w, m, turn);
		Mover_Multiply(w, w, back);
		for (int k = 0; k < 3; k++)
		{
			up[k] = (k == 1) ? gap : 0;
		}
		for (int k = 0; k < 3; k++)
		{
			turned[k] = (w[k][0] * up[0] + w[k][1] * up[1] + w[k][2] * up[2]) >> 12;
		}
		inst->matrix.t[0] += turned[0] - up[0];
		inst->matrix.t[1] += turned[1] - up[1];
		inst->matrix.t[2] += turned[2] - up[2];
	}
	Mover_AxisTurn(turn, 2, angle & 0xfff);
	Mover_Multiply(m, m, turn);

	if (s_moverSway[bottom].broken)
	{
		// struck: it flies off from where it stands now, turned as it is (0x20a8098)
		const u32 way = Mover_Random(mover, 1);

		own->flying = 1;
		memcpy(own->from, inst->matrix.t, sizeof(own->from));
		own->flyAngle = angle << 4;
		own->spin = (Mover_Random(mover, 2) & 0x8000) ? SWAY_FLY_SPIN : -SWAY_FLY_SPIN;
		own->vel[0] = SWAY_FLY_OUT * MATH_Sin(way >> 4) / 4096.0f;
		own->vel[1] = SWAY_FLY_UP;
		own->vel[2] = SWAY_FLY_OUT * MATH_Cos(way >> 4) / 4096.0f;
	}
}

// A struck Pokey's part (state 2 of 0x20a73b0): it flies, falling 0.25 a tick and turning
// 15 degrees a tick, down through the ground. Every placed Pokey has s[1] 1, which keeps
// it broken for the rest of the race (0x20a7750), so it does not grow back.
static void Mover_SwayFly(struct Instance *inst, struct MoverSway *own, s32 m[3][3], s32 dt)
{
	s32 turn[3][3];

	for (own->tickMS60 += (u32)dt * 60; own->tickMS60 >= 1000; own->tickMS60 -= 1000)
	{
		for (int i = 0; i < 3; i++)
		{
			own->pos[i] += own->vel[i];
		}
		own->vel[1] -= 0.25f;
		own->flyAngle += own->spin;
	}
	if (own->pos[1] < -SWAY_FLY_GONE)
	{
		inst->flags |= HIDE_MODEL;
		return;
	}
	for (int i = 0; i < 3; i++)
	{
		inst->matrix.t[i] = own->from[i] + (s32)(own->pos[i] * MOVER_LEV_X3 / 3);
	}
	Mover_AxisTurn(turn, 2, (own->flyAngle >> 4) & 0xfff);
	Mover_Multiply(m, m, turn);
}

// Any kart's touch on a MOVER_STRUCK_TOUCHED mover. A moving tree (0x1a3, 0x2095ef4), solid,
// shakes: its animation runs a frame a tick faster for 30 ticks from the last touch. A Monty
// Mole (0x199), which hurts, is flung straight up turning (0x20e329c), dazed, and drops into
// its hole until its next run.
struct MoverShake
{
	u32 tickMS60;
	s16 left;   // ticks of the faster shake still to run
	s16 extra;  // frames its animation is ahead of its keys'
};

static struct MoverShake s_moverShake[MOVER_MOST_LISTS];

static void Mover_Touched(struct ConvertedMover *mover, struct Instance *inst, const SVec3 *records)
{
	struct MoverStruck *s = &s_moverStruck[mover->list];

	if ((records[0].z & MOVER_DAMAGE_MASK) == 0)
	{
		s_moverShake[mover->list].left = TREE_SHAKE_TICKS;
		return;
	}
	if ((s->kind != MOVER_STRUCK_NONE) || s->gone)
	{
		return;
	}
	memset(s, 0, sizeof(*s));
	s->kind = MOVER_STRUCK_TOUCHED;
	s->scale = 1;
	s->cycle = mover->direction;
	memcpy(s->at, inst->matrix.t, sizeof(s->at));
	s->vel[1] = MOLE_FLUNG;
	s->spin = (Mover_Random(mover, 1) & 0x8000) ? MOLE_SPIN : -MOLE_SPIN;
}

// A shaken tree's animation, ahead of its keys': a frame a tick more while it shakes. Where
// its keys hold it at its first frame, standing, it runs on two frames a tick to there, as
// the game's runs on at the speed it shook at (0x2095af4).
static void Mover_Shake(struct Instance *inst, struct ConvertedMover *mover, s32 dt)
{
	struct MoverShake *k = &s_moverShake[mover->list];
	const u32 loop = Mover_AnimLoop(inst);

	if ((loop == 0) || ((k->left == 0) && (k->extra == 0)))
	{
		return;
	}
	for (k->tickMS60 += (u32)dt * 60; k->tickMS60 >= 1000; k->tickMS60 -= 1000)
	{
		if (k->left > 0)
		{
			k->left--;
			k->extra = (s16)((k->extra + 1) % loop);
		}
		else if ((k->extra != 0) && (inst->animFrame == 0))
		{
			// its keys stand it at its first frame
			k->extra = (s16)((k->extra + 2 >= (s32)loop) ? 0 : k->extra + 2);
		}
	}
	inst->animFrame = (s16)((inst->animFrame + k->extra) % loop);
}

static void Mover_HitKarts(struct ConvertedMover *mover, struct Instance *inst, const SVec3 *records, s32 m[3][3])
{
	const int damage = mover->harmless ? 0 : (records[0].z & MOVER_DAMAGE_MASK);
	const s32 share = mover->hitShare ? mover->hitShare : MOVER_SCALE_ONE;

	if ((records[1].x == 0) || ((damage == 0) && !((u16)records[0].z & MOVER_FLAG_SOLID)))
	{
		return;
	}

	for (int i = 0; i < 8; i++)
	{
		struct Driver *driver = GAME_TRACKER->drivers[i];
		s32 dx, dy, dz, local[3], half[3];
		int wasSpinning, inside = 1;

		if ((driver == NULL) || Mover_InGrace(i))
		{
			continue;
		}

		dx = driver->instSelf->matrix.t[0] - inst->matrix.t[0];
		dy = driver->instSelf->matrix.t[1] - inst->matrix.t[1];
		dz = driver->instSelf->matrix.t[2] - inst->matrix.t[2];
		for (int axis = 0; axis < 3; axis++)
		{
			const SVec3 *middle = &records[MOVER_RECORD_MIDDLE];
			const s32 centre = (axis == 0) ? middle->x : (axis == 1) ? middle->y : middle->z;

			half[axis] = ((((axis == 0) ? records[1].x : (axis == 1) ? records[1].y : records[1].z) * share) >> 12) + MOVER_KART_RADIUS;
			local[axis] = ((dx * m[0][axis] + dy * m[1][axis] + dz * m[2][axis]) >> 12) - ((centre * share) >> 12);
			inside = inside && (local[axis] > -half[axis]) && (local[axis] < half[axis]);
		}

		if (!inside)
		{
			continue;
		}

		// the mask, CTR's Star: what MKDS lets a Star kart strike plays its struck
		// reaction, and only what stops a Star kart stops it; nothing hurts it
		if ((driver->actionsFlagSet & ACTION_MASK_WEAPON) && (damage != MOVER_ITEM_BOX))
		{
			if (((u16)records[0].z & MOVER_FLAG_SOLID) && ((u16)records[0].z & MOVER_FLAG_STAR_WALL))
			{
				Mover_PushOut(driver, m, local, half);
				NativeDev_MoverHit(mover->list, i, MOVER_EVENT_PUSH);
			}
			if (Mover_StrikeKind(records) == MOVER_STRUCK_TOUCHED)
			{
				Mover_Touched(mover, inst, records);
				continue;
			}
			if (((u16)records[0].z & MOVER_FLAG_SWAY) && (Mover_SwayBottom(mover) >= 0) && !s_moverSway[Mover_SwayBottom(mover)].broken)
			{
				// a Pokey breaks apart, every part flying off (0x20a8098)
				s_moverSway[Mover_SwayBottom(mover)].broken = 1;
				Mover_LogHit(mover, records, i, driver, "struck");
				NativeDev_MoverHit(mover->list, i, MOVER_EVENT_STRUCK);
				if ((driver->actionsFlagSet & ACTION_BOT) == 0)
				{
					OtherFX_Play_Echo(MOVER_STAR_SOUND, 1, (driver->actionsFlagSet & ACTION_ENGINE_ECHO) != 0);
				}
				continue;
			}
			if ((Mover_StrikeKind(records) != MOVER_STRUCK_NONE) && (s_moverStruck[mover->list].kind == MOVER_STRUCK_NONE))
			{
				Mover_Strike(mover, inst, records, driver);
				Mover_LogHit(mover, records, i, driver, "struck");
				NativeDev_MoverHit(mover->list, i, MOVER_EVENT_STRUCK);
			}
			continue;
		}

		if (damage == MOVER_ITEM_BOX)
		{
			struct ScratchpadStruct sps;

			sps.Input1.modelID = DYNAMIC_PLAYER;
			if (RB_CrateWeapon_LInC(inst, driver->instSelf->thread, &sps))
			{
				Mover_LogHit(mover, records, i, driver, "hit");
				NativeDev_MoverHit(mover->list, i, MOVER_EVENT_CRATE);
			}
			continue;
		}

		if ((u16)records[0].z & MOVER_FLAG_SOLID)
		{
			Mover_PushOut(driver, m, local, half);
			Mover_LogHit(mover, records, i, driver, "push");
			NativeDev_MoverHit(mover->list, i, MOVER_EVENT_PUSH);
		}
		if (Mover_StrikeKind(records) == MOVER_STRUCK_TOUCHED)
		{
			Mover_Touched(mover, inst, records);
		}

		if (damage == 0)
		{
			continue;
		}

		wasSpinning = driver->kartState == KS_SPINNING;
		if (RB_Hazard_HurtDriver(driver, damage, 0, 0) && !wasSpinning)
		{
			s_moverGraceUntil[i] = GAME_TRACKER->framesInThisLEV + MOVER_HIT_GRACE;
			Mover_LogHit(mover, records, i, driver, "hit");
			NativeDev_MoverHit(mover->list, i, MOVER_EVENT_HURT);
			if ((u16)records[0].z & MOVER_FLAG_STRIKE_ON_HIT)
			{
				Mover_Strike(mover, inst, records, driver);
				NativeDev_MoverHit(mover->list, i, MOVER_EVENT_STRUCK);
			}
			if (((u16)records[0].z & MOVER_FLAG_SWAY) && (Mover_SwayBottom(mover) >= 0))
			{
				s_moverSway[Mover_SwayBottom(mover)].hitTicks = SWAY_HIT_TICKS;
			}
			if ((driver->actionsFlagSet & ACTION_BOT) == 0)
			{
				OtherFX_Play_Echo(MOVER_HIT_SOUND, 1, (driver->actionsFlagSet & ACTION_ENGINE_ECHO) != 0);
			}
		}
	}
}

// What a staked Chain Chomp or a Boo does is aimed at the player's kart, so it runs here,
// one MKDS tick (1/60 s) at a time, in level units (numbers as the game's, in world units
// times the course's scale). Read from the game: docs/TRACK-CONVERTER.md#movers.
enum
{
	CHASE_TICK_MS_X3 = 50,
	CHOMP_WANDER = 0,
	CHOMP_LUNGE = 1,
	CHOMP_BACK = 2,
	CHOMP_STATE_TICKS = 181,
	CHOMP_HOP_TICKS = 24,
	CHOMP_LEAD_TICKS = 20, // how far ahead of the kart it aims: the game's lead is not read
	GHOST_OFF = 0,
	GHOST_SHOWN = 1,
	GHOST_FADING = 2,
	GHOST_GROW_TICKS = 40,
	GHOST_FADE_TICKS = 16,
	GHOST_SWELL = 20, // world units the height swings: the game's is not read
};

struct MoverChase
{
	s32 acc3;   // ms times three not yet run as ticks
	u32 seed;
	s32 state, count, hop;
	float x, z, vx, vz, tx, tz;          // where it is, its speed, where it goes
	float kartX, kartZ, kartVX, kartVZ;  // the player's kart last tick, and its speed
	float fwdX, fwdZ;                    // the way the kart last went
	// a Boo
	s32 life, delay, share, yaw, swing, phase, phaseStep, rise, riseStep, lift;
	float ox, oz, radius;
};

static struct MoverChase s_moverChase[MOVER_MOST_LISTS];

static s32 Chase_Rand(struct MoverChase *c, s32 below)
{
	c->seed = c->seed * 1103515245u + 12345u;
	return (s32)((c->seed >> 16) % (u32)below);
}

static const struct Driver *Chase_Player(void)
{
	return GAME_TRACKER->drivers[0];
}

// The player's kart this tick: where it is and how fast it goes, and the way it last went.
static void Chase_Kart(struct MoverChase *c)
{
	const struct Driver *kart = Chase_Player();
	float x, z, dx, dz, size;

	if (kart == NULL)
	{
		return;
	}
	x = (float)kart->instSelf->matrix.t[0];
	z = (float)kart->instSelf->matrix.t[2];
	dx = x - c->kartX;
	dz = z - c->kartZ;
	if (dx * dx + dz * dz < 64 * 64) // not the first tick, nor a respawn
	{
		c->kartVX = dx;
		c->kartVZ = dz;
		size = sqrtf(dx * dx + dz * dz);
		if (size > 0.5f)
		{
			c->fwdX = dx / size;
			c->fwdZ = dz / size;
		}
	}
	c->kartX = x;
	c->kartZ = z;
}

static int Chase_Near(const struct MoverChase *c, float x, float z, float reach)
{
	const float dx = c->kartX - x, dz = c->kartZ - z;

	if (Mover_DevHeld() || (getenv("CTR_DEV_MOVERS_OPEN") != NULL))
	{
		return 1;
	}
	return (Chase_Player() != NULL) && (dx * dx + dz * dz < reach * reach);
}

// -> how many ticks of the game's objects this frame runs.
static int Chase_Ticks(struct MoverChase *c, s32 dt)
{
	int ticks = 0;

	c->acc3 += dt * 3;
	while (c->acc3 >= CHASE_TICK_MS_X3)
	{
		c->acc3 -= CHASE_TICK_MS_X3;
		ticks++;
	}
	return ticks;
}

static void Chomp_Clamp(float *x, float *z, float sx, float sz, float leash, float *vx, float *vz)
{
	const float dx = *x - sx, dz = *z - sz, size = sqrtf(dx * dx + dz * dz);

	if (size > leash)
	{
		const float nx = dx / size, nz = dz / size, out = *vx * nx + *vz * nz;

		*x = sx + nx * leash;
		*z = sz + nz * leash;
		if (out > 0) // the chain stops it going further out
		{
			*vx -= nx * out;
			*vz -= nz * out;
		}
	}
}

static void Chomp_Tick(struct MoverChase *c, const SVec3 *records)
{
	const float sx = records[MOVER_RECORD_POINTS].x, sz = records[MOVER_RECORD_POINTS].z;
	const float leash = records[2].x, home = records[2].z, unit = records[MOVER_RECORD_POINTS + 1].z / 256.0f;
	const float nearest = records[MOVER_RECORD_POINTS + 1].x, farthest = records[MOVER_RECORD_POINTS + 1].y;
	float dx, dz, size;

	c->hop = (c->hop + 1) % CHOMP_HOP_TICKS;
	switch (c->state)
	{
	case CHOMP_WANDER:
		if (Chase_Near(c, sx, sz, records[2].y))
		{
			// it aims once, where the kart will be, as far as its chain lets it
			float zero = 0;
			c->state = CHOMP_LUNGE;
			c->count = 0;
			c->vx = c->vz = 0;
			c->tx = c->kartX + c->kartVX * CHOMP_LEAD_TICKS;
			c->tz = c->kartZ + c->kartVZ * CHOMP_LEAD_TICKS;
			Chomp_Clamp(&c->tx, &c->tz, sx, sz, leash, &zero, &zero);
			break;
		}
		dx = c->tx - c->x;
		dz = c->tz - c->z;
		size = sqrtf(dx * dx + dz * dz);
		if (size <= unit)
		{
			// a new point on the disc round the stake, away from the last
			for (int tries = 0; tries < 5; tries++)
			{
				const s32 angle = Chase_Rand(c, 4096);
				const float r = nearest + (farthest - nearest) * Chase_Rand(c, 4096) / 4096.0f;
				const float nx = sx + r * MATH_Cos(angle) / 4096.0f, nz = sz + r * MATH_Sin(angle) / 4096.0f;

				c->tx = nx;
				c->tz = nz;
				if ((nx - c->x) * (nx - c->x) + (nz - c->z) * (nz - c->z) >= nearest * nearest)
				{
					break;
				}
			}
			break;
		}
		c->vx = dx / size * unit;
		c->vz = dz / size * unit;
		c->x += c->vx;
		c->z += c->vz;
		break;

	case CHOMP_LUNGE:
		c->vx += (c->tx - c->x) / 128;
		c->vz += (c->tz - c->z) / 128;
		if (c->vx * c->vx + c->vz * c->vz > 64 * unit * unit)
		{
			c->vx *= 0.7f;
			c->vz *= 0.7f;
		}
		dx = c->tx - c->x;
		dz = c->tz - c->z;
		if (dx * dx + dz * dz < 225 * unit * unit)
		{
			c->vx *= 0.5f;
			c->vz *= 0.5f;
		}
		c->x += c->vx;
		c->z += c->vz;
		Chomp_Clamp(&c->x, &c->z, sx, sz, leash, &c->vx, &c->vz);
		if (++c->count >= CHOMP_STATE_TICKS)
		{
			c->state = CHOMP_BACK;
			c->count = 0;
			c->vx = c->vz = 0;
		}
		break;

	case CHOMP_BACK:
		dx = c->x - sx;
		dz = c->z - sz;
		if (dx * dx + dz * dz > home * home)
		{
			c->vx += (sx - c->x) / 1024;
			c->vz += (sz - c->z) / 1024;
			if (c->vx * c->vx + c->vz * c->vz > unit * unit)
			{
				c->vx *= 0.9f;
				c->vz *= 0.9f;
			}
			c->x += c->vx;
			c->z += c->vz;
		}
		if (++c->count >= CHOMP_STATE_TICKS)
		{
			c->state = CHOMP_WANDER;
			c->tx = c->x;
			c->tz = c->z;
		}
		break;
	}
}

// A staked Chain Chomp: wanders round its stake, lunges at the player's kart when it
// comes near, comes back. It hops on a flat plane, whatever is under it.
static void Mover_Chomp(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records, s32 m[3][3], s32 dt)
{
	struct MoverChase *c = &s_moverChase[mover->list];
	const float unit = records[MOVER_RECORD_POINTS + 1].z / 256.0f;
	const int ticks = Chase_Ticks(c, dt);
	float hop;

	if (c->seed == 0)
	{
		c->seed = (u32)mover->list * 2654435761u + 1;
		c->x = c->tx = (float)mover->homeX;
		c->z = c->tz = (float)mover->homeZ;
	}
	if (Mover_StruckHolds(mover))
	{
		// struck, it lies, then comes back to its stake
		c->state = CHOMP_BACK;
		c->count = 0;
		c->vx = c->vz = 0;
	}
	for (int i = 0; i < ticks; i++)
	{
		Chase_Kart(c);
		Chomp_Tick(c, records);
	}

	hop = (float)c->hop;
	inst->matrix.t[0] = (s32)c->x;
	inst->matrix.t[1] = records[MOVER_RECORD_POINTS].y + (s32)((3.0f * hop - 0.125f * hop * hop) * unit);
	inst->matrix.t[2] = (s32)c->z;
	if ((c->vx != 0) || (c->vz != 0))
	{
		const float size = sqrtf(c->vx * c->vx + c->vz * c->vz);
		Mover_Face(mover, MOVER_FLAG_FACE_PATH, m, c->vx / size, c->vz / size, dt);
	}
	else
	{
		Mover_Face(mover, MOVER_FLAG_FACE_PATH, m, mover->faceX, mover->faceZ, 0);
	}
}

// A link of its chain, on a line from the stake's top to the Chomp, sagging.
static void Mover_Link(struct Instance *inst, const SVec3 *records)
{
	const int head = records[2].x;
	const float share = records[2].y / 4096.0f;
	const SVec3 *top = &records[MOVER_RECORD_POINTS];
	const float rest = records[MOVER_RECORD_POINTS + 1].x;

	if ((head < 0) || (head >= MOVER_MOST_LISTS))
	{
		return;
	}
	inst->matrix.t[0] = top->x + (s32)((s_moverAt[head][0] - top->x) * share);
	inst->matrix.t[1] = (s32)(rest + (top->y - rest) * (1 - share)) - records[2].z;
	inst->matrix.t[2] = top->z + (s32)((s_moverAt[head][2] - top->z) * share);
}

// The way player 1's camera looks, in 4096ths of a turn, as MKDS's Boos take their
// camera's yaw each tick (0x2094000): from the camera to the kart, so a Boo stays
// in view through a turn. Fixed at its first tick, Boos lagged to the outside of
// every bend and left the screen.
static s32 Ghost_LookYaw(const struct MoverChase *c, float kartX, float kartZ)
{
	const struct PushBuffer *pb = &GAME_TRACKER->pushBuffer[0];
	float lookX = kartX - (float)pb->pos.x, lookZ = kartZ - (float)pb->pos.z;

	if (lookX * lookX + lookZ * lookZ < 1.0f)
	{
		lookX = c->fwdX;
		lookZ = c->fwdZ;
	}
	return (s32)(atan2f(lookX, lookZ) * 4096 / 6.2831853f);
}

static void Ghost_Spawn(struct MoverChase *c, const SVec3 *records)
{
	const float unit = records[2].z / 256.0f;
	const s32 angle = Chase_Rand(c, 4096);
	const float r = Chase_Rand(c, 10) * unit;
	c->state = GHOST_SHOWN;
	c->share = 0;
	c->life = 300 + Chase_Rand(c, 150);
	c->ox = r * MATH_Sin(angle) / 4096.0f;
	c->oz = r * MATH_Cos(angle) / 4096.0f;
	c->radius = (60 + Chase_Rand(c, 13)) * unit;
	// within 60 degrees either way of where the camera looks, kept as it turns (Mover_Ghost)
	c->yaw = (Chase_Rand(c, 0x555) - 0x2aa) * 16;
	c->swing = 0x1000 + Chase_Rand(c, 0x1000);
	c->phase = 0;
	c->phaseStep = 96 + Chase_Rand(c, 48);
	c->lift = 25 + Chase_Rand(c, 26);
	c->rise = 0;
	c->riseStep = 256 + Chase_Rand(c, 128);
}

static void Ghost_Tick(struct MoverChase *c, const SVec3 *records)
{
	const SVec3 *group = &records[MOVER_RECORD_POINTS];
	const int near = Chase_Near(c, group->x, group->z, records[2].x);

	switch (c->state)
	{
	case GHOST_OFF:
		if (!near)
		{
			// the next time the kart comes, four at once, then the last two a while apart
			c->delay = (records[2].y < 4) ? Chase_Rand(c, 15) : (records[2].y - 3) * (1 + Chase_Rand(c, 20));
			break;
		}
		if (c->delay-- <= 0)
		{
			Ghost_Spawn(c, records);
		}
		break;

	case GHOST_SHOWN:
		c->share += 4096 / GHOST_GROW_TICKS;
		if (c->share > 4096)
		{
			c->share = 4096;
		}
		if (!near || (--c->life <= 0))
		{
			c->state = GHOST_FADING;
		}
		break;

	case GHOST_FADING:
		c->share -= 4096 / GHOST_FADE_TICKS;
		if (c->share <= 0)
		{
			c->share = 0;
			c->state = GHOST_OFF;
			c->delay = Chase_Rand(c, 20);
		}
		break;
	}
	c->phase += c->phaseStep;
	c->rise += c->riseStep;
}

// A Boo: when the player's kart comes near its group, it rings the kart, swaying from
// side to side and bobbing, for a few seconds, then fades and comes again.
// -> whether it is not there just now.
static int Mover_Ghost(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records, s32 dt)
{
	struct MoverChase *c = &s_moverChase[mover->list];
	const float unit = records[2].z / 256.0f;
	const int ticks = Chase_Ticks(c, dt);
	const struct Driver *kart = Chase_Player();
	float cx, cy, cz;
	s32 theta, height;

	if (c->seed == 0)
	{
		c->seed = (u32)mover->list * 2654435761u + 1;
		c->fwdZ = 1;
		c->delay = -1;
	}
	for (int i = 0; i < ticks; i++)
	{
		Chase_Kart(c);
		Ghost_Tick(c, records);
	}
	if ((c->share == 0) || ((kart == NULL) && !Mover_DevHeld()))
	{
		inst->flags |= HIDE_MODEL;
		return 1;
	}

	if (Mover_DevHeld())
	{
		// held to be looked at: round its group's point
		cx = records[MOVER_RECORD_POINTS].x;
		cy = records[MOVER_RECORD_POINTS].y;
		cz = records[MOVER_RECORD_POINTS].z;
	}
	else
	{
		// where the kart is drawn this frame, not where it was at the last tick
		cx = (float)kart->instSelf->matrix.t[0];
		cy = (float)kart->instSelf->matrix.t[1];
		cz = (float)kart->instSelf->matrix.t[2];
	}
	// eased between ticks by the share of the next one this frame has run, so a Boo
	// glides at any frame rate instead of stepping on the game's 60 ticks a second
	{
		const s32 part = c->acc3 * 4096 / CHASE_TICK_MS_X3;
		const s32 phase = c->phase + ((c->phaseStep * part) >> 12);
		const s32 rise = c->rise + ((c->riseStep * part) >> 12);
		theta = (Ghost_LookYaw(c, cx, cz) * 16 + c->yaw + ((c->swing * MATH_Cos((u32)(phase >> 4) & 0xfff)) >> 12)) >> 4;
		height = c->lift + ((GHOST_SWELL * (4096 - MATH_Cos((u32)(rise >> 4) & 0xfff))) >> 13);
	}
	inst->flags &= ~HIDE_MODEL;
	inst->matrix.t[0] = (s32)(cx + c->ox + c->radius * MATH_Sin(theta & 0xfff) / 4096.0f);
	inst->matrix.t[1] = (s32)(cy + (10 + height) * unit);
	inst->matrix.t[2] = (s32)(cz + c->oz + c->radius * MATH_Cos(theta & 0xfff) / 4096.0f);
	inst->scale.x = (s16)((inst->instDef->scale.x * c->share) >> 12);
	inst->scale.y = (s16)((inst->instDef->scale.y * c->share) >> 12);
	inst->scale.z = (s16)((inst->instDef->scale.z * c->share) >> 12);
	mover->hitShare = c->share ? c->share : 1;
	return 0;
}

// CTR_DEV_MOVER_LOG=<file>: each mover's place and turn every 293 frames (or
// CTR_DEV_MOVER_LOG_EVERY), for tools/tracks/mover_check.py.
static void Mover_Log(const struct ConvertedMover *mover, const struct Instance *inst, const SVec3 *records)
{
	const char *path = getenv("CTR_DEV_MOVER_LOG");
	const char *every = getenv("CTR_DEV_MOVER_LOG_EVERY");
	const int period = (every != NULL) ? atoi(every) : 293;

	if ((path != NULL) && (period > 0) && ((GAME_TRACKER->framesInThisLEV % period) == 0))
	{
		FILE *file = fopen(path, "a");

		if (file != NULL)
		{
			// the whole matrix: a log turning about its own length keeps its diagonal
			fprintf(file, "%d %d %d %d %d", mover->list, records[0].x, inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]);
			for (int i = 0; i < 9; i++)
			{
				fprintf(file, " %d", inst->matrix.m[i / 3][i % 3]);
			}
			fprintf(file, " %d %d %d %u\n", inst->scale.y, inst->animFrame, (inst->flags & HIDE_MODEL) != 0, mover->patternStep); // an animated model that stays put moves too, and one that shows and hides; last, its texture pattern's step
			fclose(file);
		}
	}
}

// tools/tracks/mover_view.py: CTR_DEV_MOVERS_ONLY draws no level, so nothing hides a
// mover, and CTR_DEV_HIDE_MOVERS draws no mover, for the frame to compare with.
static void Mover_DevView(struct Instance *inst)
{
	if (getenv("CTR_DEV_MOVERS_ONLY") != NULL)
	{
		GAME_TRACKER->renderFlags &= ~RENDER_FLAG_DRAW_LEVEL;
	}
	if (getenv("CTR_DEV_HIDE_MOVERS") != NULL)
	{
		inst->flags |= HIDE_MODEL;
	}
}

// An animated model's frame (tools/tracks/mkds_movers.py animate). Its count is of half frames,
// and a half frame is one of MKDS's ticks, 60 a second; the renderer eases the odd ones. It loops:
// on its keys' clock, or for anything else from the level's start and the tick it starts at (a).
// The ticks of an instance's animation's loop, 0 for a model with none.
static u32 Mover_AnimLoop(const struct Instance *inst)
{
	const struct Model *model = inst->model;

	if ((model == NULL) || (model->numHeaders <= 0) || (PSX_GET(model->headers)[0].numAnimations == 0) || (PSX_GET(PSX_GET(model->headers)[0].ptrAnimations) == NULL) ||
	    (PSX_GET(PSX_GET(PSX_GET(model->headers)[0].ptrAnimations)[0]) == NULL))
	{
		return 0;
	}
	return PSX_GET(PSX_GET(PSX_GET(model->headers)[0].ptrAnimations)[0])->numFrames & 0x7fff;
}

static void Mover_Animate(struct Instance *inst, const struct ConvertedMover *mover, const SVec3 *records)
{
	const u32 loop = Mover_AnimLoop(inst);
	u32 ticks;

	if ((loop == 0) || (records[0].x == MOVER_TURNS) || ((records[0].x == MOVER_KEYS) && ((u16)records[0].z & MOVER_FLAG_ANIM_KEYS)))
	{
		return; // none, or its keys say (Mover_TurnByKeys, Mover_FollowKeys)
	}
	ticks = mover->timeMS * 60 / 1000;
	if (records[0].x == MOVER_STILL)
	{
		ticks += (u16)records[2].x;
	}
	inst->animIndex = 0;
	inst->animFrame = (s16)(ticks % loop);
}

// A model whose textures change (tools/tracks/mkds_movers.py, TIMED_PATTERNS and KEYED_PATTERNS) has
// a table of texture layouts a step of its pattern, one after another from its header's, and this,
// which its header's moverPattern points to: nothing else reads that word of a model. Not animtex: the level's
// model list holds a mover's model, and CTR_CycleTex would run it. ticks: its loop, the step it shows each
// tick on its mover's clock; 0: its keys say (Mover_FollowKeys).
struct MoverPattern
{
	u16 layouts;
	u16 ticks;
	u8 step[];
};

static const struct MoverPattern *Mover_PatternOf(const struct Instance *inst)
{
	const struct Model *model = inst->model;

	if ((model == NULL) || (model->numHeaders <= 0))
	{
		return NULL;
	}
	return PSX_GET(PSX_GET(model->headers)[0].moverPattern);
}

// tick: where its loop is, its mover's clock in ticks unless its motion says otherwise (a flipper's stroke)
static void Mover_Pattern(struct Instance *inst, struct ConvertedMover *mover, u32 tick)
{
	const struct MoverPattern *pattern = Mover_PatternOf(inst);

	if ((pattern != NULL) && (pattern->ticks != 0))
	{
		mover->patternStep = pattern->step[tick % pattern->ticks];
	}
}

// A projectile for each local driver. On grass it comes in from the outer side of
// the racing line, follows that kart until it lands, then bounces away.
static int Mover_GrassProjectile(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records, s32 dt)
{
	const int player = records[2].x;
	struct Driver *driver = (player >= 0 && player < GAME_TRACKER->numPlyrCurrGame) ? GAME_TRACKER->drivers[player] : NULL;
	if (Mover_DevHeld())
	{
		inst->flags &= ~HIDE_MODEL;
		inst->matrix.t[0] = mover->homeX;
		inst->matrix.t[1] = mover->homeY;
		inst->matrix.t[2] = mover->homeZ;
		return 0;
	}
	inst->flags |= HIDE_MODEL;
	if (driver == NULL || driver->currBlockTouching == NULL || (driver->actionsFlagSet & ACTION_BOT))
	{
		mover->segment = 0;
		return 1;
	}

	if (mover->segment == 0)
	{
		if (driver->currBlockTouching->terrain_type != TERRAIN_SLOWGRASS)
		{
			return 1;
		}
		mover->segment = 1;
		mover->rollAngle = 0;
		mover->heldMS = 0;
	}

	mover->heldMS += dt * 30;
	mover->rollAngle += mover->heldMS / 1000;
	mover->heldMS %= 1000;
	const s32 age = mover->rollAngle;
	const float unit = (u16)records[0].y / 256.0f;
	const s32 *kart = driver->instSelf->matrix.t;

	if (mover->segment == 1)
	{
		const SVec3 *path = &records[MOVER_RECORD_POINTS];
		const int count = Mover_NumPoints(mover);
		float nearest = HUGE_VALF;
		float dx = 0, dy = 0, dz = 0;
		for (int i = 0; i < count; i++)
		{
			const float x = (float)kart[0] - path[i].x, z = (float)kart[2] - path[i].z;
			const float y = (float)kart[1] - path[i].y;
			const float dist = x*x + y*y + z*z;
			if (dist < nearest)
			{
				dx = x;
				dy = y;
				dz = z;
				nearest = dist;
			}
		}
		const float reach = (age < 40 && nearest > 1.0f) ? (80 - 2 * age) * unit / sqrtf(nearest) : 0;
		inst->matrix.t[0] = kart[0] + (s32)(dx * reach);
		inst->matrix.t[1] = kart[1] + (s32)(dy * reach);
		inst->matrix.t[2] = kart[2] + (s32)(dz * reach);
		if (age >= 40)
		{
			mover->segment = 2;
			mover->rollAngle = 0;
			mover->homeX = kart[0];
			mover->homeY = kart[1];
			mover->homeZ = kart[2];
			if (!(driver->actionsFlagSet & ACTION_MASK_WEAPON) &&
			    RB_Hazard_HurtDriver(driver, records[0].z & MOVER_DAMAGE_MASK, 0, 0))
			{
				const float push = nearest > 1.0f ? 8 * unit * 256 / sqrtf(nearest) : 0;
				COLL_MOVED_AddCarry(driver, -(s32)(dx * push), 0, -(s32)(dz * push));
				Mover_LogHit(mover, records, player, driver, "hit");
				NativeDev_MoverHit(mover->list, player, MOVER_EVENT_HURT);
			}
		}
	}
	else
	{
		if (age > 30)
		{
			mover->segment = 0;
			return 1;
		}
		inst->matrix.t[0] = mover->homeX;
		inst->matrix.t[1] = mover->homeY + (s32)((2.3f * age - 0.15f * age * (age + 1)) * unit);
		inst->matrix.t[2] = mover->homeZ;
	}
	mover->patternStep = (age / 8) % 3;
	inst->flags &= ~HIDE_MODEL;
	return 0;
}

static int Mover_Exhaust(struct Instance *inst, struct ConvertedMover *mover, const SVec3 *records)
{
	const int parent = records[2].x;
	const u32 period = (u16)records[2].y;
	const u32 first = (u16)records[2].z;
	const u32 life = (u16)records[MOVER_RECORD_POINTS + 1].x;
	inst->flags |= HIDE_MODEL;
	if (parent < 0 || parent >= MOVER_MOST_LISTS || period == 0 || life == 0 || mover->timeMS < first)
	{
		return 1;
	}

	const s16 sin = s_moverForward[parent][0];
	const s16 cos = s_moverForward[parent][1];
	if (sin == 0 && cos == 0)
	{
		return 1;
	}
	const u32 phase = (mover->timeMS - first) % period;
	const u32 cycle = (mover->timeMS - first) / period;
	if (phase >= life)
	{
		return 1;
	}
	if (mover->segment == 0 || mover->direction != (s32)cycle)
	{
		const SVec3 *mount = &records[MOVER_RECORD_POINTS];
		mover->homeX = s_moverAt[parent][0] + ((mount->x * cos + mount->z * sin) >> 12);
		mover->homeY = s_moverAt[parent][1] + mount->y;
		mover->homeZ = s_moverAt[parent][2] + ((mount->z * cos - mount->x * sin) >> 12);
		mover->segment = 1;
		mover->direction = (s32)cycle;
	}

	const float elapsed = phase * 0.03f; // 30 source updates a second
	const float unit = (u16)records[0].y / 256.0f;
	inst->matrix.t[0] = mover->homeX;
	inst->matrix.t[1] = mover->homeY + (s32)((1.1f * elapsed - 0.012f * elapsed * elapsed) * unit);
	inst->matrix.t[2] = mover->homeZ;
	const float size = 0.5f + 0.5f * phase / life;
	inst->scale.x = (s16)(inst->instDef->scale.x * size);
	inst->scale.y = (s16)(inst->instDef->scale.y * size);
	inst->scale.z = (s16)(inst->instDef->scale.z * size);
	inst->flags &= ~HIDE_MODEL;
	return 0;
}

static void ConvertedMover_ThTick(struct Thread *t)
{
	struct ConvertedMover *mover = t->object;
	struct Instance *inst = t->inst;
	const SVec3 *records = Mover_Records(mover);
	// CTR_DEV_MOVERS_REST: every mover holds its placed pose (mover_pose_check.py)
	const s32 frameMS = (getenv("CTR_DEV_MOVERS_REST") != NULL) ? 0 : GAME_TRACKER->elapsedTimeMS;
	// a struck reaction may hold its own motion meanwhile
	const s32 dt = Mover_StruckHolds(mover) ? 0 : frameMS;
	s32 m[3][3], turn[3][3];
	int hidden = 0, struck;
	u32 patternTick;

	mover->timeMS += dt;
	patternTick = mover->timeMS * 60 / 1000;
	if ((records[0].x != MOVER_KEYS) && (records[0].x != MOVER_GHOST))
	{
		inst->flags &= ~HIDE_MODEL; // a struck reaction hides it a while; keys and a Boo say for themselves
	}
	if ((records[0].x == MOVER_SPIN) || (records[0].x == MOVER_SWING) || (records[0].x == MOVER_PULSE) || (records[0].x == MOVER_STILL) || (records[0].x == MOVER_TURNS))
	{
		// it stays where it was placed; the last tick drew it at its first piece's place
		inst->matrix.t[0] = mover->homeX;
		inst->matrix.t[1] = mover->homeY;
		inst->matrix.t[2] = mover->homeZ;
	}
	Mover_Base(records, m);

	switch (records[0].x)
	{
	case MOVER_PATH:
		Mover_FollowPath(inst, mover, records, m, dt);
		if ((u16)records[0].z & MOVER_FLAG_SWAY)
		{
			Mover_Sway(inst, mover, m, dt);
		}
		break;

	case MOVER_KEYS:
		hidden = Mover_FollowKeys(inst, mover, records, m, dt);
		Mover_Shake(inst, mover, dt);
		break;

	case MOVER_SPIN:
	{
		const float speed = (Mover_NumPoints(mover) > 0) ? Mover_CycleSpeed(mover->timeMS, &records[MOVER_RECORD_POINTS]) : 1.0f;
		const s32 before = mover->rollAngle;

		mover->along += speed * records[2].y * dt / 1000.0f;
		mover->rollAngle = (s32)mover->along;
		Mover_AxisTurn(turn, records[2].x, mover->rollAngle & 0xfff);
		Mover_Multiply(m, m, turn);
		if (((u16)records[0].z & MOVER_FLAG_CARRIES) && (mover->rollAngle != before))
		{
			Mover_Carry(inst, records, m, mover->rollAngle - before);
		}
		break;
	}

	case MOVER_TURNS:
		Mover_TurnByKeys(inst, mover, records, m);
		break;

	case MOVER_CHOMP:
		Mover_Chomp(inst, mover, records, m, dt);
		break;

	case MOVER_LINK:
		Mover_Link(inst, records);
		break;

	case MOVER_GHOST:
		hidden = Mover_Ghost(inst, mover, records, dt);
		break;

	case MOVER_GRASS_PROJECTILE:
		hidden = Mover_GrassProjectile(inst, mover, records, dt);
		break;

	case MOVER_SKY_SPRITES:
	case MOVER_BURST_SPRITES:
		inst->flags |= HIDE_MODEL;
		return;

	case MOVER_EXHAUST:
		hidden = Mover_Exhaust(inst, mover, records);
		break;

	case MOVER_SWING:
		if (records[2].y == 0)
		{
			// a flipper: rest, stroke out over 29 ticks and back, wait
			const SVec3 *stroke = &records[MOVER_RECORD_POINTS];
			const u32 out = 29 * MOVER_TICK_MS_X3 / 3, wait = stroke->z * MOVER_TICK_MS_X3 / 3;
			const u32 at = mover->timeMS % (out + out + wait);
			const s32 share = (at < out) ? (s32)(at * 4096 / out) : (at < out + out) ? (s32)((out + out - at) * 4096 / out) : 0;

			Mover_AxisTurn(turn, records[2].x, stroke->x - ((stroke->y * share) >> 12));
			// its lights: the pattern's loop is one stroke, held at its last step until the next
			patternTick = at * 60 / 1000;
			if ((Mover_PatternOf(inst) != NULL) && (patternTick >= Mover_PatternOf(inst)->ticks))
			{
				patternTick = Mover_PatternOf(inst)->ticks - 1;
			}
		}
		else
		{
			Mover_AxisTurn(turn, records[2].x, (MATH_Sin((s32)(mover->timeMS % (u32)records[2].y) * 4096 / records[2].y) * records[2].z) >> 12);
		}
		Mover_Multiply(m, m, turn);
		break;

	case MOVER_ORBIT:
	{
		const s32 angle = (s32)((mover->timeMS + records[2].z) % (u32)records[2].y) * 4096 / records[2].y;
		const s32 across = (records[2].x * MATH_Sin(angle)) >> 12, along = (records[2].x * MATH_Cos(angle)) >> 12;

		inst->matrix.t[0] = mover->homeX + ((m[0][0] * across + m[0][1] * along) >> 12);
		inst->matrix.t[1] = mover->homeY + ((m[1][0] * across + m[1][1] * along) >> 12);
		inst->matrix.t[2] = mover->homeZ + ((m[2][0] * across + m[2][1] * along) >> 12);
		Mover_Identity(m); // a picture: the game turns it to the camera
		break;
	}
	}

	struck = Mover_Struck(mover, inst, records, m, frameMS, &hidden);
	Mover_Animate(inst, mover, records);
	Mover_Pattern(inst, mover, patternTick);
	Mover_Store(inst, m);
	Mover_Log(mover, inst, records);
	NativeDev_TrackMover(mover->list, inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]);
	if (mover->list < MOVER_MOST_LISTS)
	{
		s_moverAt[mover->list][0] = inst->matrix.t[0];
		s_moverAt[mover->list][1] = inst->matrix.t[1];
		s_moverAt[mover->list][2] = inst->matrix.t[2];
		s_moverForward[mover->list][0] = m[0][2];
		s_moverForward[mover->list][1] = m[2][2];
		s_moverTimeMS[mover->list] = mover->timeMS;
	}
	Mover_DevView(inst);
	if (records[0].x == MOVER_PULSE)
	{
		const u32 phase = (records[2].x != 0) ? ((mover->timeMS + (u32)((u16)records[2].x - records[2].z)) % (u16)records[2].x) : 0;
		const int out = phase < (u32)records[2].y;

		// grows over 33 ticks, shrinks over 100 after its time
		const u32 on = records[2].y, off = (u32)records[2].x - on;
		float share = 0;

		if (records[2].x == 0)
		{
			share = 1;
		}
		else if (phase < MOVER_FLAME_GROW)
		{
			share = (float)phase / MOVER_FLAME_GROW;
		}
		else if (out)
		{
			share = 1;
		}
		else if (phase - on < MOVER_FLAME_SHRINK)
		{
			share = 1 - (float)(phase - on) / MOVER_FLAME_SHRINK;
		}
		(void)off;
		inst->scale.y = (s16)(inst->instDef->scale.y * share);
		if (share < 0.5f)
		{
			Mover_Place(mover, inst, m);
			return;
		}
	}
	if (!hidden && !struck && records[0].x != MOVER_GRASS_PROJECTILE)
	{
		Mover_HitKarts(mover, inst, records, m);
	}
	Mover_Place(mover, inst, m);
}

static void Mover_ViewSprite(struct PrimMem *primMem, u32 *ot, const struct TextureLayout *texture,
                             int x, int y, int w, int h, int light)
{
	POLY_FT4 *poly = primMem->cursor;
	if ((u8 *)poly + sizeof(*poly) > (u8 *)primMem->end)
	{
		return;
	}
	// Mover textures describe triangle corners. Reconstruct the full sprite rectangle.
	const u8 texU[3] = {texture->u0, texture->u1, texture->u2};
	const u8 texV[3] = {texture->v0, texture->v1, texture->v2};
	u8 left = texU[0], right = texU[0], top = texV[0], bottom = texV[0];
	for (int i = 1; i < 3; i++)
	{
		if (texU[i] < left) left = texU[i];
		if (texU[i] > right) right = texU[i];
		if (texV[i] < top) top = texV[i];
		if (texV[i] > bottom) bottom = texV[i];
	}
	setUV4(poly, left, top, right, top, left, bottom, right, bottom);
	poly->clut = texture->clut;
	poly->tpage = texture->tpage;
	setPolyFT4(poly);
	setRGB0(poly, light, light, light);
	setXY4(poly, x, y, x + w, y, x, y + h, x + w, y + h);
	AddPrim(ot, poly);
	primMem->cursor = poly + 1;
}

static void Mover_WorldSprite(const struct PushBuffer *view, struct PrimMem *primMem,
                              const struct TextureLayout *texture, const float pos[3], float extent)
{
	const MATRIX *matrix = &view->matrix_ViewProj;
	float camera[3];
	for (int i = 0; i < 3; i++)
	{
		camera[i] = matrix->t[i] + (matrix->m[i][0] * pos[0] + matrix->m[i][1] * pos[1] +
		                           matrix->m[i][2] * pos[2]) / 4096.0f;
	}
	if (camera[2] <= 32 || camera[2] >= 0x7fe0)
	{
		return;
	}
	const float project = view->distanceToScreen_PREV / camera[2];
	const int size = (int)(extent * project + 0.5f);
	const int x = view->rect.w / 2 + (int)(camera[0] * project) - size / 2;
	const int y = view->rect.h / 2 + (int)(camera[1] * project) - size / 2;
	if (size > 0 && x + size >= 0 && y + size >= 0 && x < view->rect.w && y < view->rect.h)
	{
		Mover_ViewSprite(primMem, &view->ptrOT[(int)camera[2] >> 5], texture, x, y, size, size, 128);
	}
}

static void Mover_RenderBurst(const struct GameTracker *gGT, const struct PushBuffer *view,
                              struct PrimMem *primMem, const struct TextureLayout *texture, const SVec3 *records)
{
	const int parent = records[2].x;
	if (parent < 0 || parent >= MOVER_MOST_LISTS)
	{
		return;
	}
	const int scheduled = records[2].y != 0;
	float origin[3], age, fall;
	int count;
	if (scheduled)
	{
		const u32 start = (u16)records[2].z;
		const u32 clock = s_moverTimeMS[parent];
		if (clock < start || clock - start >= 570)
		{
			return;
		}
		const SVec3 *hole = &records[MOVER_RECORD_POINTS];
		origin[0] = hole->x;
		origin[1] = hole->y;
		origin[2] = hole->z;
		age = (clock - start) * 0.06f;
		fall = 0.15f;
		count = gGT->numPlyrCurrGame == 1 ? 8 : 4;
	}
	else
	{
		const struct MoverStruck *strike = &s_moverStruck[parent];
		if (strike->kind != MOVER_STRUCK_BURST || strike->ticks >= 52)
		{
			return;
		}
		for (int i = 0; i < 3; i++)
		{
			origin[i] = (float)strike->at[i];
		}
		age = strike->ticks * 0.5f;
		fall = 0.37f;
		count = gGT->numPlyrCurrGame == 1 ? 40 : gGT->numPlyrCurrGame == 4 ? 16 : 24;
	}
	const float unit = (u16)records[0].y / 256.0f;
	u32 seed = 401u + parent;
	for (int i = 0; i < count; i++)
	{
		seed = seed * 1664525u + 1013904223u;
		const int yaw = i * 4096 / count;
		const float speed = scheduled ? 0.8f + (seed & 3) * 0.01f : 4.5f + (seed & 7) * 0.1f;
		const float reach = speed * age * unit;
		const float velocityY = scheduled ? 4.8f + ((seed >> 8) % 10) * 0.1f : 2.6f + ((seed >> 8) % 20) * 0.5f;
		const float y = velocityY * age - fall * age * (age + 1);
		if (y < -3.0f)
		{
			continue;
		}
		const float pos[3] = {
			origin[0] + (MATH_Sin(yaw) / 4096.0f) * reach,
			origin[1] + (y - (scheduled ? 4.0f : 0.0f)) * unit,
			origin[2] + (MATH_Cos(yaw) / 4096.0f) * reach,
		};
		Mover_WorldSprite(view, primMem, texture, pos, (1.6f + ((seed >> 16) & 7) * 0.4f) * unit);
	}
}

void ConvertedMover_RenderEffects(struct GameTracker *gGT, const struct PushBuffer *view, struct PrimMem *primMem)
{
	if (!s_hasViewEffects)
	{
		return;
	}

	const int width = view->rect.w;
	const int height = view->rect.h;
	u32 *ot = &view->ptrOT[0x3ff];

	for (struct Thread *thread = gGT->threadBuckets[STATIC].thread; thread != NULL; thread = thread->siblingThread)
	{
		if (thread->funcThTick != ConvertedMover_ThTick)
		{
			continue;
		}
		const struct ConvertedMover *mover = thread->object;
		const SVec3 *records = Mover_Records(mover);
		if (records[0].x != MOVER_SKY_SPRITES && records[0].x != MOVER_BURST_SPRITES)
		{
			continue;
		}
		const struct Model *model = thread->inst->model;
		if (model == NULL || model->numHeaders <= 0)
		{
			continue;
		}
		const struct ModelHeader *header = PSX_GET(model->headers);
		const PsxTextureLayoutPtr *layouts = PSX_GET(header->ptrTexLayout);
		const struct TextureLayout *texture = layouts != NULL ? PSX_GET(layouts[0]) : NULL;
		if (texture == NULL)
		{
			continue;
		}
		if (records[0].x == MOVER_BURST_SPRITES)
		{
			Mover_RenderBurst(gGT, view, primMem, texture, records);
			continue;
		}
		if (records[2].z == 2)
		{
			const u32 frames = gGT->framesInThisLEV;
			const int capacity = gGT->numPlyrCurrGame == 1 ? 50 : 25;
			u32 random = 0x13f97u + (u32)(view - gGT->pushBuffer);
			for (int i = 0; i < capacity; i++)
			{
				random = random * 1664525u + 1013904223u;
				const int speed = 8 + (random & 15);
				const int y = (int)(((random >> 16) + frames * speed) & 0xfff) * height / 4096;
				const int sway = MATH_Sin((frames * 19 + (random >> 12)) & 0xfff) >> 10;
				const int baseX = (int)(((random >> 4) - view->rot.y * (1 + i % 3)) & 0xfff) * width / 4096;
				const int size = 2 + (random >> 29) % 3;
				Mover_ViewSprite(primMem, &view->ptrOT[24], texture, baseX + sway, y, size, size, 128);
			}
			continue;
		}
		const SVec3 *sprites = &records[MOVER_RECORD_POINTS];
		const int count = Mover_NumPoints(mover);
		for (int i = 0; i < count; i++)
		{
			// Project a direction in world space. A sky sprite has no camera translation.
			const int yaw = ((u16)sprites[i].x >> 4) & 0xfff;
			const float direction[3] = {
				-MATH_Sin(yaw) / 4096.0f,
				sprites[i].y / 180.0f,
				MATH_Cos(yaw) / 4096.0f,
			};
			const MATRIX *matrix = &view->matrix_ViewProj;
			float camera[3];
			for (int axis = 0; axis < 3; axis++)
			{
				camera[axis] = matrix->m[axis][0] * direction[0] +
				               matrix->m[axis][1] * direction[1] +
				               matrix->m[axis][2] * direction[2];
			}
			if (camera[2] <= 1024.0f)
			{
				continue;
			}
			const float project = view->distanceToScreen_PREV / camera[2];
			const int cx = width / 2 + (int)(camera[0] * project);
			const int cy = height / 2 + (int)(camera[1] * project);
			const int w = (records[2].x * sprites[i].z * height + 12000) / 24000;
			const int h = (records[2].y * sprites[i].z * height + 12000) / 24000;
			const int x = cx - w / 2, y = cy - h / 2;
			if (w <= 0 || h <= 0 || x + w < 0 || x >= width || y + h < 0 || y >= height)
			{
				continue;
			}
			const int light = records[2].z ? 96 + MATH_Sin((gGT->framesInThisLEV * 25 + i * 541) & 0xfff) / 128 : 128;
			Mover_ViewSprite(primMem, ot, texture, x, y, w, h, light);
		}
	}
}

// The texture layouts an instance draws with this frame: its model's, or for a mover whose
// textures change, its pattern step's table (struct MoverPattern). The renderer asks as it
// queues the instance.
PsxTextureLayoutPtr *ConvertedMover_TexLayout(const struct Instance *inst, const struct ModelHeader *mh)
{
	const struct MoverPattern *pattern;
	const struct ConvertedMover *mover;

	if ((inst->thread == NULL) || (inst->thread->funcThTick != ConvertedMover_ThTick))
	{
		return PSX_GET(mh->ptrTexLayout); // and a retail model's moverPattern is not ours to read
	}
	pattern = PSX_GET(mh->moverPattern);
	if (pattern == NULL)
	{
		return PSX_GET(mh->ptrTexLayout);
	}
	mover = inst->thread->object;
	return PSX_GET(mh->ptrTexLayout) + mover->patternStep * pattern->layouts;
}

// An item box's own thread is the crate's, from its first break to its regrowth, so
// its mover's is not in inst->thread.
static int Mover_HasThread(const struct Instance *inst)
{
	for (struct Thread *t = GAME_TRACKER->threadBuckets[STATIC].thread; t != NULL; t = t->siblingThread)
	{
		if ((t->inst == inst) && (t->funcThTick == ConvertedMover_ThTick))
		{
			return 1;
		}
	}
	return 0;
}

// Every level loads at the same address, so what is kept of one level's movers is
// cleared when the next level's instances are made (INSTANCE_LevInitAll): a list's
// pieces kept from the last course were other instances of this one, moved with it.
void ConvertedMover_LevelStart(const struct InstDef *definitions, int count)
{
	int pieces = 0;
	for (int i = 0; i < count; i++)
	{
		pieces += (definitions[i].modelID == CONVERTED_MOVER_ID) && (definitions[i]._pad_scale != 0);
	}
	s_moverPieceFree = pieces ? MEMPACK_AllocMem(pieces * sizeof(struct MoverPiece), "Mover pieces") : NULL;
	s_moverPieceRemaining = (s_moverPieceFree != NULL) ? pieces : 0;
	memset(s_moverPieceHead, 0, sizeof(s_moverPieceHead));
	memset(s_moverPieceTail, 0, sizeof(s_moverPieceTail));
	memset(s_moverAt, 0, sizeof(s_moverAt));
	memset(s_moverForward, 0, sizeof(s_moverForward));
	memset(s_moverTimeMS, 0, sizeof(s_moverTimeMS));
	s_hasViewEffects = 0;
	memset(s_moverGraceUntil, 0, sizeof(s_moverGraceUntil));
	memset(s_moverStruck, 0, sizeof(s_moverStruck));
	memset(s_moverChase, 0, sizeof(s_moverChase));
	memset(s_moverSway, 0, sizeof(s_moverSway));
	memset(s_moverShake, 0, sizeof(s_moverShake));
}

void ConvertedMover_LInB(struct Instance *inst)
{
	struct ConvertedMover *mover;
	struct Thread *t;
	const SVec3 *records;
	int itemBox;

	if (Mover_DrawnOnly(inst))
	{
		Mover_AddPiece(inst);
		return;
	}
	if ((inst->thread != NULL) || Mover_HasThread(inst))
	{
		return;
	}

	t = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct ConvertedMover), NONE, SMALL, STATIC), ConvertedMover_ThTick, "mover", NULL);
	if (t == NULL)
	{
		const char *path = getenv("CTR_DEV_MOVER_LOG");
		FILE *file = (path != NULL) ? fopen(path, "a") : NULL;

		if (file != NULL)
		{
			fprintf(file, "unborn %d\n", inst->instDef->unk28);
			fclose(file);
		}
		return;
	}

	mover = t->object;
	t->inst = inst;
	memset(mover, 0, sizeof(struct ConvertedMover));
	mover->list = inst->instDef->unk28;
	itemBox = (Mover_Records(mover)[0].z & MOVER_DAMAGE_MASK) == MOVER_ITEM_BOX;
	inst->thread = itemBox ? NULL : t;
	mover->direction = 1;
	mover->homeX = inst->matrix.t[0];
	mover->homeY = inst->matrix.t[1];
	mover->homeZ = inst->matrix.t[2];

	records = Mover_Records(mover);
	if (records[0].x == MOVER_SKY_SPRITES || records[0].x == MOVER_BURST_SPRITES)
	{
		s_hasViewEffects = 1;
		inst->flags |= HIDE_MODEL;
	}
	if ((u16)records[0].z & MOVER_FLAG_CARRIES)
	{
		inst->depthBiasNormal = MOVER_FLOOR_DEPTH_BIAS;
	}
	if (records[0].x == MOVER_KEYS)
	{
		mover->direction = 0;
		mover->timeMS = (u32)records[2].z * records[0].y;
	}
	if (records[0].x == MOVER_PATH)
	{
		if (records[2].z != 0)
		{
			mover->homeX = mover->homeZ = 0;
		}
		mover->segment = records[2].y;
		mover->faceX = (float)records[3].z / 4096;
		mover->faceZ = (float)records[5].z / 4096;
	}
}
#endif
