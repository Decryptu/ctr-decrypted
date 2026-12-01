"""Convert a Mario Kart 64 course from the player's own ROM into an installed custom track package.

  python tools/tracks/mk64_convert.py <rom.z64> mario_raceway --title "Mario Raceway" --disc <ctr-u.bin>

mk64.py reads the ROM; this file turns a course into what trackconv.build takes (docs/TRACK-SOURCES.md):
what the game draws, its collision with each surface as the KCL type that means the same, the CPU path as
the route, and the item boxes. Per-course facts (which display lists are drawn and how, which collide, the
height under which Lakitu comes) are the game's own, from src/racing/render_courses.c in the decompilation.
"""
import argparse, math, os, random, struct, sys
from collections import defaultdict, namedtuple
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mk64, n64, mkds_motion, mkds_movers, mkds_view, track_picture
from trackconv import *  # noqa: F403

# The four MK64 courses MKDS remade run 1.36 to 1.69 times longer laps there (1.53 on average): an MK64 unit is
# this many MKDS world units, the converter's own (trackconv), so a course has the size MKDS gives a kart course.
MK64_TO_WORLD = 1.5

# SURFACE_TYPE (include/mk64.h) of a floor -> its KCL type. The rear tyres' drag (kart_attributes.c, D_800E28B0)
# is 0 on road, about 0.3 on the dirt, sand and snow a course runs on, which MKDS's remakes made plain road, 0.28
# on snow beside the road and 0.58 on what lies off it. Its ice (Sherbet Land) grips less: CTR's Icy Road.
ROAD, OFF_ROAD, SLOW_DIRT, WALL, FALL, BOOST_RAMP = 0x00, 0x03, 0x05, 0x08, 0x0a, 0x12
ICE = 0x18  # no MKDS KCL type: trackconv gives it CTR's Icy Road
OFF_ROAD_SNOW = 0x19  # synthetic KCL type for CTR's Snow terrain
SURFACES = {
    0x01: ROAD, 0x02: ROAD, 0x03: ROAD, 0x04: ROAD, 0x05: ROAD, 0x06: ROAD, 0x07: SLOW_DIRT, 0x08: OFF_ROAD,
    0x09: ICE, 0x0a: SLOW_DIRT, 0x0b: OFF_ROAD_SNOW, 0x0c: ROAD, 0x0d: SLOW_DIRT, 0x0e: ROAD, 0x0f: ROAD,
    0x10: ROAD, 0x11: ROAD, 0xfc: BOOST_RAMP, 0xfd: FALL, 0xfe: BOOST_RAMP, 0xff: ROAD,
}
SURFACE_DEFAULT = 0xff  # -1 as the s8 the game stores: walls and guard rails
TUMBLE_VERTEX_FLAG = 1  # three flagged vertices set the source ground flag 0x400: off-course ground, a rescue here
RESCUE_VERTEX_FLAG = 2  # three flagged vertices set 0x800, which Lakitu checks on the ground face
NO_COLLISION_FLAG = 4  # a triangle whose three vertices all carry it is drawn only (add_collision_triangle)
FLOOR_FLAG, WALL_FLAG = 0x8000, 0x2000  # a section's flags: only its walls collide, or only its floors
SEAM = 1  # MK64 units: collision corners this close are one
ROAD_OVERLAY_GAP = 24  # MK64 units: includes sloped road copies rising 20 units above the collision surface
ROAD_COPY_MIN_AREA, ROAD_COPY_MIN_SHARE = 16, 0.07  # discard narrow cuts between section variants
BURIED_PROBE = 4  # MK64 units in front of a wall's top edge where the floor is looked for
WALKABLE_STEP = 18  # maximum MK64 riser between adjacent driving surfaces
WALKABLE_TREAD = 16  # minimum MK64 tread depth behind a riser; thin fence caps are walls, not stairs
FLOOR_MATCH = 16  # maximum vertical correction from a source floor to its visible cover
FLOOR_MATCH_MIN = 2.25  # leave room for the render seam overlap within the floor check's height tolerance
FLOOR_SLIT = 16  # MK64 units: widest slit between a ground edge and a wall's foot that collision bridges
COPY_PARALLEL = 0.99  # cosine: a display copy of a road lies parallel to it, within about 8 degrees
FALL_DEPTH = 30  # func_80295C6C subtracts 20 from gCourseMinY, then the rescue code subtracts another 10
FALL_CELL = 32  # MK64 units: the squares of the fall floor left out over dry ground under it
SNOW = 0x05
GRID_SIDE, GRID_FIRST, GRID_STEP = 20, 30, 20  # MK64 units

# How the course's own display lists are drawn: render mode, both sides or not
OPA, EDGE, XLU = 'opa', 'edge', 'xlu'


class Spec:
    """One course: its id in CourseTable, where its segment 6 holds its CPU path, item boxes and track sections, and
    what render_courses.c draws and collides with. Offsets and addresses are the game's, the same in every release."""
    def __init__(self, cid, title, path, boxes, sections, lists, draw=(), collide=(), fall=None, sky=None, skip=(), foliage=None, scale=None, dry=None, traffic=False, trains=False, ferry=False, rocks=False, piranhas=None, cows=False, palms=False, jungle=False, water=None, grid_x=None, rescue_zones=(), finish_marker=False, raised_boxes=()):
        self.id, self.title, self.path, self.boxes, self.sections = cid, title, path, boxes, sections
        self.lists = lists  # (segment, offset, count, mode, both sides, rise): the arrays of section lists it draws
        self.draw = draw  # (display list, mode, both sides): what else render_<course> draws
        self.collide = collide  # (segment 7 list, surface): what collides besides the track sections
        self.fall = fall  # D_8015F8E4: Lakitu comes under this height; None: FALL_DEPTH under the lowest collision
        self.sky = sky  # sky_colors: top and horizon, each value's low byte
        self.skip = set(skip)  # segment 7 lists the game empties at 100cc and 150cc (nullify_displaylist)
        self.foliage = foliage  # Foliage, or None
        self.dry = dry  # a surface whose ground under fall keeps Lakitu to FALL_DEPTH under the course
        self.water = water  # a separate water display list whose surface triggers rescue
        self.grid_x = grid_x  # the start X used by spawn_players.c, if different from the path's first point
        self.finish_marker = finish_marker
        self.raised_boxes = raised_boxes  # item box centres placed independently of the ground
        self.rescue_zones = rescue_zones  # (x0, z0, x1, z1, height) from func_802AAB4C
        self.scale = scale or MK64_TO_WORLD  # smaller where the course would not fit a LEV
        self.traffic, self.trains, self.ferry, self.rocks = traffic, trains, ferry, rocks  # TRAFFIC drives it; TRAIN_CARS, the ferry, ROCK_SPAWNS run on it
        self.piranhas, self.cows, self.palms, self.jungle = piranhas, cows, palms, jungle  # (segment 6 spawns, display list) of its piranha plants; COW_LISTS, PALMS, JUNGLE_TREES stand on it


class Foliage:
    """A course's trees, bushes or cacti (spawn_foliage): its spawn list in segment 6, the textures it loads into
    segment 3 (as offsets in the shared texture block and their sizes), and by a spawn's id (None: any) the display
    list its actor draws, the palette loaded before it in segment 13 (or None) and the actor's trunk: radius and height."""
    def __init__(self, spawns, count, textures, kinds):
        self.spawns, self.count, self.textures, self.kinds = spawns, count, textures, kinds


TREE_TLUT = 0x0d004c68  # common_tlut_trees_import

# Toad's Turnpike's traffic (vehicle_utils.inc.c, initialize_toads_turnpike_vehicle): seven of each kind drive the CPU
# path its way, the i-th starting at point i * points / 7 + the kind's own start. Each kind: its near display list
# (toads_turnpike_dl_0, 3, 6, 9 in segment 9) and the scale its actor draws it at, its start, and half its length and
# width as is_collide_with_vehicle tests a kart's middle against them, 20 over or under it.
TRAFFIC = [('box_truck', 0x09000140, 1.0, 0, 55.0, 12.5), ('school_bus', 0x090001f0, 1.0, 75, 70.0, 12.5),
           ('tanker_truck', 0x090002a0, 1.0, 50, 55.0, 12.5), ('car', 0x09000350, 0.1, 25, 11.5, 8.5)]
TRAFFIC_EACH = 7
TRAFFIC_HEIGHT = 20.0
BOX_TRUCK_CARGO = (0x06023858, 0x060238a0, 0x060238e8)  # its actor's state, 0 to 2 as the trucks spawn
# A vehicle's type is its lane: the i-th of a kind is i % 3, as in time trials (a race draws it at random). Its lane
# is a share of the way from the left side path to the right one, MAX_SEPARATION either side of the CPU path; past
# point LANE_NARROWS the outer lanes close in (func_80013C74). Type 2 drives faster than the others.
LANES = ((-0.7, 0.0, 0.7), (-0.5, -0.5, 0.5))
LANE_NARROWS = 0x28a
MAX_SEPARATION = 50.0  # cpu_CourseMaximumSeparation for Toad's Turnpike
# Speeds in units a vehicle update, one each frame of 30 a second (update_vehicles): (gCCSelection * 90 / 216) + these,
# the fast lane's and the others'. CTR has no engine class: 100cc's, the middle one.
TRAFFIC_FAST, TRAFFIC_SLOW, TRAFFIC_CC = 4.583333333333333, 2.9166666666666665, 1
VEHICLE_UPDATES = 30
TRAFFIC_PATH_STEP = 2  # of the CPU path's points a vehicle's path keeps, about 40 units apart
Lane = namedtuple('Lane', 'points loop')  # a path a mover follows, as mkds_movers.place reads one

# A lit actor (G_LIGHTING: its vertices carry normals) under D_800DC610[1]: ambient 115, diffuse 255. MK64 lights it
# from the camera's side as it turns; a CTR model's colours are fixed, so the light is baked from this slant.
ACTOR_AMBIENT, ACTOR_DIFFUSE = 115, 255
ACTOR_LIGHT = np.array([0.4, 0.8, 0.45]) / np.linalg.norm([0.4, 0.8, 0.45])

# A vehicle path (generate_2d_path): a quadratic B-spline through the path's points, a point every 20 units
VEHICLE_PATH_GAP = 20.0

# Kalimari Desert's trains (init_vehicles_trains, update_vehicle_trains): two, on the train path (segment 6) half of it
# apart from point 160 of the vehicle path, at 5 units an update on the ground under its first point. Each is five
# passenger cars, a tender and the locomotive at the front, each so many vehicle path points ahead of the one behind,
# each its own list (render_actor_train_*), its wheels at their offsets, and half its length and width a kart's middle
# is thrown by (handle_trains_interactions, which tests no height).
TRAIN_PATH = 0x6c60
TRAINS, TRAIN_START, TRAIN_SPEED = 2, 160, 5.0
TRAIN_SMALL_WHEEL, TRAIN_BIG_WHEEL, TRAIN_WHEELS_TEXTURE = 0x06022db8, 0x06022d70, 0x06022d28
# A wheel turns about its axle so many degrees an update (update_actor_train_*: backwards, as MK64's do).
TRAIN_CARS = [  # name, how many, path points ahead of the one behind, lists, wheels (list, offset), their turn, half length, half width
    ('passenger_car', 5, 4, [0x06020a20, 0x06020a08], [(TRAIN_SMALL_WHEEL, (x, 6, z)) for z in (28, 12, -8, -24) for x in (17, -17)], -9, 30.0, 20.0),
    ('tender', 1, 3, [0x0601f228], [(TRAIN_SMALL_WHEEL, (x, 6, z)) for z in (8, -8) for x in (17, -17)], -7, 30.0, 20.0),
    ('locomotive', 1, 4, [0x0601c0f0, 0x0601b978], [(TRAIN_SMALL_WHEEL, (x, 6, z)) for z in (32, 16) for x in (17, -17)]
     + [(TRAIN_BIG_WHEEL, (x, 12, z)) for z in (-12, -34) for x in (17, -17)], -9, 60.0, 20.0)]

# D.K.'s Jungle Parkway's paddle boat (init_vehicles_ferry, update_vehicle_paddle_boats): one, on the ferry path from its
# start, at 40 under the water's zero. It slows by 0.04 an update to 0.2 while the way 5 points ahead is more than 0x1770
# of a turn from its heading, and speeds up by 0.02 to 2 otherwise, turning at most 0x3c or 0x1e an update. Its lists are
# render_actor_paddle_boat's; a kart within 200 along it, 60 across and under 60 over it tumbles.
# Its four crossing signals (spawn_course_actors, render_actor_railroad_crossing): lit, seen from both sides, each at a
# place and turn, of one of two crossings. A crossing is on while a train's locomotive is within a share of the
# vehicle path (func_80013054: from CROSSING_FROM less 0.1 to past it by 0.01 a car and 0.01 more); then its timer runs
# 1 to 40 a tick, the right lamp lit under 20 and the left one from 20, else neither (dl_crossing_*, one after another
# from the right one's 0x10AE8). Here each list is a keyed mover shown while it is the one drawn.
CROSSING_LISTS = (0x06010d38, 0x06010ae8, 0x06010c10)  # neither lamp, the right one, the left one
CROSSING_FROM = (0.42299348, 0.72017354)
CROSSING_SIGNALS = [((-1680, 2, 35), 0, 1), ((-1600, 2, 35), 0, 1), ((-2459, 2, 2263), -45, 0), ((-2467, 2, 2375), -45, 0)]  # place, turn, crossing
CROSSING_FLASH = 40
TRAIN_CARS_BEHIND = 6  # a tender and five passenger cars: gTrainList[i].numCars in one-player races

FERRY_PATH, FERRY_Y = 0x7520, -40.0
FERRY_LISTS = [0x0600e730, 0x0600e058]  # boat_dl and railings_dl: between dl_E700 and the vertices at 0xE740, and before dl_E068
FERRY_WHEEL, FERRY_WHEEL_AT, FERRY_WHEEL_TURN = 0x0600fc28, (0.0, 16.0, -255.0), 5  # paddle_wheel_dl, before dl_FC38; degrees an update
FERRY_SPEED, FERRY_SLOW, FERRY_FAST, FERRY_LOOK = 1.6666666, (0.2, 0.04, 0x3c), (2.0, 0.02, 0x1e), 5
FERRY_TURNING = 0x1770
FERRY_HALF = (60.0, 60.0, 200.0)  # across, over it, along

# Choco Mountain's falling rocks (spawn_falling_rocks, update_actor_falling_rocks), a game tick at a time: each starts
# 10 over its spawn, falls 0.1 faster a tick to 2, and where it meets the ground (a ball of ROCK_SIZE) is pushed out
# along its normal, keeps only its speed along it (and half its speed into it again when ROCK_DEEP into it), and leaps
# at 1.2 times the speed it fell at. Under the course's fall height it waits its spawn's ticks and starts again. It is
# lit (d_course_choco_mountain_dl_falling_rock, after dl_6F88's 11 commands), and a kart it touches is squished.
ROCK_SPAWNS, ROCK_LIST = 0x7230, 0x06006fe0
ROCK_WAIT = (60, 120, 180)  # ticks, by its spawn's id
ROCK_ABOVE, ROCK_SIZE, ROCK_DEEP = 10.0, 10.0, 3.5
ROCK_FALL, ROCK_FASTEST, ROCK_LEAP = 0.1, 2.0, 1.2
ROCK_MOST_TICKS = 3600  # where one never falls off (it can bounce in place for good), it starts again after a minute

# Mario Raceway's and Royal Raceway's piranha plants (spawn_piranha_plants, render_actor_piranha_plant): a picture turned
# to the camera, its texture one of nine frames (gTexturePiranhaPlant1-9, loaded into segment 3 after the trees), its
# list drawing it with its own palette. Within 300 of a kart its timer runs from 0 to 60 and on from 6, a frame each 6
# ticks to the last, and stays at 0 otherwise (the first frame): here a loop of its timer from 0 that a gate holds at
# its start until a kart is within PIRANHA_NEAR. It is solid (query_and_resolve_collision_player_actor, 5 wide), and a
# kart with a Star sends it away for good.
PIRANHA_TEXTURES = [0x56408, 0x5662c, 0x5688c, 0x56ad0, 0x56cf0, 0x56ec8, 0x57084, 0x57288, 0x57590]  # in the shared texture block
PIRANHA_TEXTURE_SIZE = 0x800
PIRANHA_TICKS = [min(t // 6, 8) for t in range(0, 61)]  # the frame each tick of its timer
PIRANHA_NEAR = 300.0
PIRANHA_SIZE = 5.0

# Moo Moo Farm's cows (render_cows): 37 pictures turned to the camera, which no kart touches, each one of five cows by
# its spawn's id, drawn by dl_13B88 (their palette) then its own list; their textures (gTextureCow01Left to 05Right) are
# loaded into segment 3 after the trees.
COW_SPAWNS, COW_SETUP = 0x14200, 0x06013b88
COW_LISTS = [0x06013c00, 0x06013ca0, 0x06013d20, 0x06013da0, 0x06013e20]  # dl_cow1-5, one after another after dl_13B88
# The Mario and Wario signs (update_actor_mario_sign, update_actor_wario_sign): each turns a degree a tick about its
# post where spawn_course_actors puts it. A Mario sign's post is solid (query_and_resolve_collision_player_actor, 7
# wide), and a kart with a Star sends it away for good; no kart touches a Wario sign.
SIGN_TURN = 60 * 4096 // 360  # 4096ths of a turn a second
SIGN_POST = 7.0
SIGNS = {'mario_raceway': (0x06009330, [(150, 40, -1300), (2520, 0, 1240)], True),  # dl_sign: after dl_9310's 4 commands
         'wario_stadium': (0x0600ca60, [(-131, 83, 286), (-2353, 72, -1608), (-2622, 79, 739)], False)}  # after dl_CA50
# Koopa Troopa Beach's palm trees (spawn_palm_trees, render_actor_palm_tree): lit, upright where they spawn, a trunk then
# a top seen from both sides, one of three by the spawn's id; a kart stops against the trunk (collision_tree, the
# actor's boundingBoxSize and height). Each list is the one before it called, then G_ENDDL.
PALM_SPAWNS = 0x18f70
PALMS = [(0x060186b8, 0x060185f8), (0x06018a08, 0x06018948), (0x06018d58, 0x06018c98)]  # (tree_trunk, tree_top)
PALM_TRUNK = (3, 13)
# D.K.'s Jungle Parkway's 95 trees (render_palm_trees): ten-byte spawns (position, id, height), ids 0, 4 and 5 a tree
# picture MK64 turns to the camera, 6 an upright palm; no kart touches them. A picture is two crossed ones here, as
# the foliage's. The lists, found by the vertices each loads (tree1's at 0xFC40) and dl_tree2's gsSPTexture before it.
JUNGLE_TREE_SPAWNS = 0x13f78
JUNGLE_TREES = {0: 0x06010cc0, 4: 0x06011dc8, 5: 0x06012ef0}
JUNGLE_PALM, JUNGLE_PALM_ID = 0x060138d0, 6
# Yoshi Valley's egg (update_actor_yoshi_egg): it circles EGG_RADIUS round a centre that far past its spawn, 0x5b of a
# turn a tick (a lap in 12 seconds), lit (dl_16D70, as near karts draw it); a kart it touches is squished, and one with
# a Star sends it bouncing. It spins EGG_SPIN degrees a tick about its height (eggRot): an animation of its model turning
# a whole turn over EGG_SPIN_TICKS, which its keys play at its rate.
EGG_AT, EGG_RADIUS, EGG_TURN, EGG_LIST, EGG_SIZE = (-2300, 0, 634), 70.0, 0x5b, 0x06016d70, 20.0
EGG_SPIN, EGG_SPIN_TICKS = -3.0, 121  # an animation's loop is an odd number of ticks
# Moo Moo Farm's moles (update_moles, func_80081AFC, func_80081924, render_object_moles). The holes are gMoleSpawns, in
# three groups; while a player is in a group's stretch of the course, its moles (5, 8 and 8 at 100cc) each wait 5 to 34
# ticks, then pick a free hole of the group at random: 9 under it, a mole rises 0.7 a tick to 9, stays 10 ticks, sinks
# 1 a tick to 3, then leaps (3.6 up, 0.25 less a tick) while its picture runs frames 1 to 6, two ticks each, and goes.
# It is a picture turned to the camera, MOLE_QUAD scaled MOLE_SCALE, its frames 32 by 64 (segment 6, MOLE_FRAMES,
# palette MOLE_TLUT). A kart it touches tumbles, and flings it. Here each hole is a keyed mover: a gate holds it until a
# kart is within MOLE_NEAR, then it waits as long as its group's moles leave it free on average and pops.
MOLE_HOLES = [[(771, 20, -2022), (807, 15, -2063), (847, 18, -2040), (913, 14, -2054), (939, 21, -1997), (941, 17, -2024), (994, 17, -1994), (863, 22, -2010)],
              [(1500, 2, 1140), (1510, 15, 1050), (1609, 21, 935), (1289, 3, 1269), (1468, 22, 1046), (1380, 12, 1154), (1297, 19, 1170), (1589, 11, 1004),
               (1414, 3, 1185), (1405, 4, 1254), (1463, 8, 1118)],
              [(701, 2, 1279), (811, 8, 1278), (791, 16, 1229), (876, 15, 1266), (984, 23, 1248), (891, 20, 1242), (920, 15, 1304), (823, 6, 1327),
               (717, 8, 1239), (695, 19, 1176), (628, 8, 1191), (724, 4, 1339)]]
MOLES = (5, 8, 8)  # out at once in each group (D_8018D1C8, D_8018D1D0, D_8018D1D8 at 100cc)
MOLE_TLUT, MOLE_FRAMES, MOLE_FRAME_COUNT = 0xfc70, 0xfe70, 7

# Spawn table signatures in the main ROM, independent of its regional offsets.
SNOWMAN_SPAWNS = '02b90000f96c000300520000f73b0005'
HEDGEHOG_SPAWNS = 'f96dffb0ffa80009f99cffa3ff6d0009'
VALLEY_FLAG_SPAWNS = 'fc7a0046fa823800fc4c0046fa033800'
BEACH_CRAB_SPAWNS = 'f8eff97e02710252f8c4f9ac02f502e4'
MOLE_QUAD, MOLE_SCALE, MOLE_SIZE = 32.0, 0.15, 6.0  # half the quad's side (D_0D0062B0); boundingBoxSize
MOLE_UNDER, MOLE_RISE, MOLE_TOP, MOLE_STAY, MOLE_SINK, MOLE_LOW = 9.0, 0.7, 9.0, 10, 1.0, 3.0
MOLE_LEAP, MOLE_FALL, MOLE_FRAME_TICKS = 3.6, 0.25, 2
MOLE_WAIT = (5, 34)
MOLE_NEAR = 600.0
COW_TEXTURES = [0x51c54, 0x51fd8, 0x5232c, 0x526b8, 0x52a20, 0x52d3c, 0x5300c, 0x532f8, 0x5363c, 0x53950]  # in the shared texture block


class FramePattern:
    """A mover model's texture frames, as mkds_movers.build_model reads a texture pattern: each material's texture
    in each frame, by the material's name."""
    def __init__(self, textures):
        self.textures = textures
        self.frames = len(next(iter(textures.values())))

    def at(self, name, frame):
        return (self.textures[name][frame], None) if name in self.textures else None


def rock_bounce(pos, speed, n, depth, deep, fell):
    """A falling rock meeting ground or a wall: pushed out along its normal, its speed along it alone (adjust_pos_orthogonally,
    half its speed into it taken off again when it is deep in), and a leap at ROCK_LEAP times the speed it fell at."""
    pos = pos - n * depth
    into = float(speed @ n)
    speed = speed - into * n - (0.5 * into * n if depth < -deep else 0.0)
    speed[1] = -ROCK_LEAP * fell
    return pos, speed


def inside_triangle(p, tri):
    """Whether p lies over a triangle, along its normal."""
    a, b, c = (np.array(v, float) for v in tri[:3])
    n = np.array(tri[3], float)
    return all(float(np.cross(q - o, p - o) @ n) >= 0 for o, q in ((a, b), (b, c), (c, a))) or \
        all(float(np.cross(q - o, p - o) @ n) <= 0 for o, q in ((a, b), (b, c), (c, a)))


def follow_vehicle_path(path, pos, index, speed):
    """update_vehicle_following_path: towards the middle of the points 3 and 4 ahead of the nearest of the nine from 2
    behind to 6 ahead, at its speed. -> (place, the nearest point)."""
    count = len(path)
    index = min([(index + k) % count for k in range(-2, 7)], key=lambda k: float(np.sum((path[k] - pos) ** 2)))
    way = (path[(index + 3) % count] + path[(index + 4) % count]) / 2 - pos
    size = float(np.linalg.norm(way))
    return (pos + way / size * speed if size > 0.01 else pos), index


def lit_rsp():
    """An RSP as an actor's render function leaves it when it sets G_LIGHTING before the actor's lists."""
    rsp = mk64.RSP()
    rsp.state = dict(rsp.state, geometry=rsp.state['geometry'] | mk64.G_LIGHTING)
    return rsp


def wheel_key(address):
    """A wheel's mover model key, by its display list."""
    return (f'wheel_{address:08x}', False, None)


def turn_rate(degrees):
    """MK64's turn of so many degrees a vehicle update, in 4096ths of a turn a second."""
    return degrees * VEHICLE_UPDATES * 4096 / 360


def lit_colour(normal, state):
    """Bake the actor's directional and ambient lights into its vertex colour."""
    n = np.array([c - 256 if c > 127 else c for c in normal[:3]], float)
    n /= max(float(np.linalg.norm(n)), 1e-9)
    light = np.array(state.get('light_direction', ACTOR_LIGHT), float)
    light /= max(float(np.linalg.norm(light)), 1e-9)
    intensity = max(0.0, float(n @ light))
    ambient = state.get('ambient', (ACTOR_AMBIENT,) * 3)
    diffuse = state.get('diffuse', (ACTOR_DIFFUSE,) * 3)
    return tuple(min(255.0, a + d * intensity) for a, d in zip(ambient, diffuse))


def sky(*v):
    """A course's sky_colors (yamls/courses/*_metadata.yml): six words, a colour in each one's low byte."""
    return tuple(c & 0xff for c in v[:3]), tuple(c & 0xff for c in v[3:])


S6, S9 = mk64.SEG6, mk64.SEG9
COURSES = {
    'mario_raceway': Spec(0, 'Mario Raceway', 0x57b0, (0x9498, 16), (0x9650, 53), [(S9, 0x1f0, 68, OPA, False, 0)],
                          draw=[(0x07003508, OPA, False), (0x07003240, OPA, False), (0x070014a0, OPA, False),
                                (0x07001140, OPA, False), (0x070008e8, OPA, False),
                                (0x07000450, EDGE, True), (0x07000240, EDGE, True), (0x070000e0, EDGE, False), (0x07000160, EDGE, False)],
                          collide=[(0x07001140, SURFACE_DEFAULT), (0x070008e8, SURFACE_DEFAULT)], sky=sky(128, 4280, 6136, 216, 7144, 32248),
                         foliage=Foliage(0x9570, 28, [(0x4f45c, 0x800)], {None: (0x06006a68, TREE_TLUT, 3, 20)}),
                         piranhas=(0x9518, 0x06006990)),  # dl_piranha_plant: 19 commands before the tree vertices at 0x6A28
    'choco_mountain': Spec(1, 'Choco Mountain', 0x47f0, (0x7250, 16), (0x72d0, 71), [(S9, 0x150, 96, OPA, False, 0)],
                           draw=[(0x07005a70, OPA, False), (0x07000828, OPA, False), (0x070008e0, OPA, False), (0x07005868, OPA, False),
                                 (0x07000448, EDGE, True), (0x070005d8, EDGE, True), (0x07000718, EDGE, False)],
                           fall=-80, sky=sky(255, 255, 255, 255, 255, 255), rocks=True,
                           skip=[0x07000000, 0x07000098, 0x07000178, 0x07000280, 0x07000340, 0x070003c8]),
    'bowsers_castle': Spec(2, "Bowser's Castle", 0x51d0, (0x9370, 13), (0x93d8, 37), [(S9, 0x1d0, 108, OPA, False, 0)],
                           draw=[(0x07000248, EDGE, False)], fall=-50, sky=sky(48, 1544, 49528, 0, 0, 0),
                           rescue_zones=[(1549, -1402, 1859, -1102, 20)],
                         foliage=Foliage(0x9290, 28, [(0x50fcc, 0x800)], {None: (0x060090c8, TREE_TLUT, 3, 17)})),
    'banshee_boardwalk': Spec(3, 'Banshee Boardwalk', 0x47f0, (0xb3d0, 17), (0xb458, 49), [(S9, 0x170, 100, OPA, False, 0)],
                              draw=[(0x07007228, OPA, False), (0x07005cd0, OPA, False), (0x07004e60, OPA, False), (0x070069b0, OPA, False),
                                    (0x07000580, EDGE, False), (0x07000060, EDGE, False), (0x07000540, EDGE, False), (0x0600b278, OPA, False),
                                    (0x07000878, XLU, False)],
                              fall=-80, sky=sky(0, 0, 0, 0, 0, 0)),
    'yoshi_valley': Spec(4, 'Yoshi Valley', 0xe150, (0x18110, 38), (0x18240, 54), [(S6, 0x183f0, 124, OPA, False, 0)],
                         sky=sky(113, 70, 255, 255, 184, 99),
                         foliage=Foliage(0x180a0, 14, [(0x4f7a4, 0x800)], {None: (0x06015b48, TREE_TLUT, 3, 23)})),
    'frappe_snowland': Spec(5, 'Frappe Snowland', 0x36e8, (0x7810, 16), (0x79a0, 48), [(S6, 0x7890, 68, OPA, False, 0)],
                            fall=-50, sky=sky(28, 11, 90, 0, 99, 164),
                         foliage=Foliage(0x7718, 31, [(0x513cc, 0x800), (0x51820, 0x800)], {None: (0x060075a0, None, 3, 17)})),
    # Its sea rises and falls between -20 and 0. Render at high tide so the shallows are visible.
    'koopa_troopa_beach': Spec(6, 'Koopa Troopa Beach', 0xb1a8, (0x18e78, 31), (0x18fd8, 106),
                               [(S6, 0x19328, 148, OPA, False, 0), (S6, 0x19578, 148, XLU, True, 0)],
                               draw=[(0x07009688, OPA, False), (0x070002c0, EDGE, True), (0x07009e70, XLU, True)],
                               fall=-20, sky=sky(48, 1688, 54136, 216, 7144, 32248), palms=True,
                               rescue_zones=[(67, 2233, 239, 2405, 0.8)], raised_boxes=[(328, 70, 2541)]),
    'royal_raceway': Spec(7, 'Royal Raceway', 0xb828, (0xdb80, 21), (0xdc28, 119), [(S9, 0x2c0, 132, OPA, False, 0)],
                          draw=[(0x0700a648, OPA, False), (0x070011a8, OPA, False), (0x070008a0, EDGE, True)],
                          fall=-60, sky=sky(238, 144, 255, 255, 224, 240),
                         foliage=Foliage(0xda78, 33, [(0x4fb3c, 0x800), (0x50d50, 0x800)], {6: (0x0600d578, TREE_TLUT, 3, 17), 7: (0x0600d4a0, TREE_TLUT, 3, 17)}),
                         piranhas=(0xd9f0, 0x0600d850)),  # dl_piranha_plant: after its vertices at 0xD810, before dl_D8E8
    'luigi_raceway': Spec(8, 'Luigi Raceway', 0xa6d0, (0xfde8, 19), (0xff28, 113), [(S9, 0x290, 120, OPA, False, 0)],
                          draw=[(0x070000e0, EDGE, False), (0x07000068, EDGE, False)], sky=sky(128, 4280, 6136, 216, 7144, 32248),
                         foliage=Foliage(0xfe80, 21, [(0x50468, 0x800), (0x50678, 0x800)], {None: (0x0600fc70, TREE_TLUT, 3, 17)})),
    'moo_moo_farm': Spec(9, 'Moo Moo Farm', 0xede8, (0x143e0, 27), (0x144b8, 77), [(S9, 0x1d0, 92, OPA, False, 0)],
                         draw=[(0x07004df8, OPA, False), (0x07005640, OPA, False), (0x07005410, OPA, False), (0x06013ff8, OPA, False),
                               (0x06014060, OPA, False), (0x070010c0, EDGE, False)],
                         sky=sky(0, 18, 255, 197, 211, 255),
                         foliage=Foliage(0x14330, 22, [(0x4fe28, 0x800), (0x50118, 0x800)], {None: (0x06013f20, TREE_TLUT, 3, 17)}), cows=True),
    'toads_turnpike': Spec(10, "Toad's Turnpike", 0x3d30, (0x23ae0, 17), (0x23b68, 23), [(S6, 0x239a0, 80, OPA, False, 0)],
                           draw=[(0x07000000, EDGE, False), (0x07000068, EDGE, False), (0x070000d8, EDGE, False)],
                           sky=sky(0, 2, 94, 209, 65, 23), traffic=True, grid_x=0),
    'kalimari_desert': Spec(11, 'Kalimari Desert', 0x6ec0, (0x22e88, 16), (0x23070, 102), [(S9, 0x1a0, 80, OPA, False, 0)],
                            draw=[(0x07001ed8, OPA, False), (0x07001b18, OPA, False), (0x07008330, OPA, False),
                                  (0x07000998, EDGE, True), (0x07000270, EDGE, True)],
                            sky=sky(195, 231, 255, 255, 192, 0), trains=True,
                         foliage=Foliage(0x22f08, 45, [(0x53c34, 0x800), (0x53f74, 0x800), (0x54270, 0x800), (0x54518, 0x800), (0x5488c, 0x800)], {5: (0x06008528, None, 3, 17), 6: (0x06008628, None, 3, 17), 7: (0x06008728, None, 3, 17)})),
    'sherbet_land': Spec(12, 'Sherbet Land', 0x4de8, (0x9b80, 20), (0x9c20, 24),
                         [(S9, 0xb0, 72, OPA, False, 0), (S9, 0x1d0, 72, XLU, False, 0)],
                         fall=-18, dry=SNOW, sky=sky(128, 4280, 6136, 216, 7144, 32248)),
    # 9,563 units long, past what a LEV holds at MK64_TO_WORLD
    'rainbow_road': Spec(13, 'Rainbow Road', 0x1cf8, (0x16338, 33), (0x16440, 15), [(S6, 0x164b8, 48, OPA, True, 0)],
                         fall=0, sky=sky(0, 0, 0, 0, 0, 0), scale=1.2),
    'wario_stadium': Spec(14, 'Wario Stadium', 0x5908, (0xcb40, 31), (0xcc38, 32), [(S9, 0x150, 108, OPA, False, 0)],
                          draw=[(0x0700a228, OPA, False), (0x07000a88, EDGE, True), (0x07000ec0, XLU, True)],
                          sky=sky(20, 30, 56, 40, 60, 110)),
    'dks_jungle_parkway': Spec(18, "D.K.'s Jungle Parkway", 0x7620, (0x13ec0, 23), (0x14338, 115), [(S6, 0x13d20, 104, EDGE, True, 0)],
                               fall=-475, sky=sky(255, 174, 0, 255, 229, 124), ferry=True, jungle=True, water=0x07003fa8,
                               finish_marker=True),
}


class Material:
    """A material as the converter describes one (nitro3d.Material's fields): an N64 texture, its wrap, and how it is drawn."""


class Textures:
    """Decodes a material's texture: tex is the key Course.material gave it."""
    def __init__(self):
        self.images = {}

    def decode(self, tex, pal):
        return self.images[tex]


def seam_weld(corners):
    """-> {corner: the corner it becomes}: corners within SEAM of an earlier one become it. Two sections of an MK64
    course can meet a unit apart, which the game's kart, testing the ground round it, never finds; the converted
    course is tested exactly, and the strip between them would be a hole."""
    cells, out = {}, {}
    for c in corners:
        if c in out:
            continue
        key = tuple(v // (2 * SEAM) for v in c)
        found = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for r in cells.get((key[0] + dx, key[1] + dy, key[2] + dz), ()):
                        if max(abs(a - b) for a, b in zip(c, r)) <= SEAM:
                            found = r
                            break
        if found is None:
            cells.setdefault(key, []).append(c)
            found = c
        out[c] = found
    return out


def wrap_bits(cm, mask):
    """An N64 tile's wrap on one axis -> (repeats, mirrors). With no mask it clamps."""
    if mask == 0 or cm & mk64.G_TX_CLAMP:
        return 0, 0
    return 1, cm & mk64.G_TX_MIRROR


def split_face(poly, cutter, axes):
    """Split a polygon by a convex projected footprint, interpolating its attributes."""
    if len(cutter) < 3:
        return [], [poly]
    x, y = axes
    origin = cutter[0]
    projected = [(corner[x] - origin[x], corner[y] - origin[y]) for corner in cutter]
    area2 = sum(ax * by - ay * bx for (ax, ay), (bx, by) in zip(projected, projected[1:] + projected[:1]))
    if area2 <= 1e-6:
        # A clipped footprint can collapse to one point at a height limit.
        return [], [poly]
    outside = []
    inside = poly
    for a, b in zip(cutter, cutter[1:] + cutter[:1]):
        dx, dy = b[x] - a[x], b[y] - a[y]
        if abs(dx) + abs(dy) < 1e-9:
            continue
        inside = [dict(v, side=np.array([dx * (v['pos'][y] - a[y]) - dy * (v['pos'][x] - a[x])]))
                  for v in inside]
        outside.append(clip(inside, 'side', 0, 0, False))
        inside = clip(inside, 'side', 0, 0, True)
        if len(inside) < 3:
            return [], [poly]
    return inside, [part for part in outside if len(part) >= 3]


def subtract_face(poly, cutter, axes, min_area):
    """Subtract a convex coplanar face, keeping the original UV and colour interpolation."""
    inside, outside = split_face(poly, cutter, axes)
    if sum(area(t) for t in fan(inside)) < min_area:
        return [poly]
    return outside


class Course:
    def __init__(self, rom, name):
        self.name = name
        self.spec = spec = COURSES[name]
        self.scale = spec.scale
        self.render_seam_tolerance = 2 * self.scale  # source sections can leave a narrow gap at a T-junction
        self.data = mk64.Course(rom, spec.id)
        self.course_corners = seam_weld(sorted({p for p, _, _, _ in self.data.vertices}))
        self.textures = Textures()
        self.mats, self.material_index = [], {}
        self.triangles = []
        self.draw_only_ground = []
        self.water_mats = set()
        self.draw()
        self.surfaces = []  # each collision triangle's MK64 surface
        self.kcl = self.collision()
        self.trim_draw_only_overlaps(self.kcl)
        self.match_drawn_floor()
        self.close_floor_slits()
        self.ground_triangles = len(self.kcl)
        self.add_foliage()
        if spec.palms:
            self.add_palms()
        if spec.jungle:
            self.add_jungle_trees()
        self.kcl += self.fall_plane()
        self.kcl += self.water_collision()
        self.route = self.cpu_route()
        self.item_boxes = [self.world(p) for p in self.spawns(*spec.boxes)]
        self.raised_item_boxes = [self.world(p) for p in spec.raised_boxes]
        self.wood_boxes = []
        # the CPU path starts on the finish line; the route starts just past it, as MKDS's does
        (start, half), ahead = self.route[0], self.route[2][0]
        self.route = self.route[1:] + self.route[:1]
        way = (ahead - start) * (1.0, 0.0, 1.0)
        way /= np.linalg.norm(way)
        side = np.array([-way[2], 0.0, way[0]]) * half
        self.start_line = (start[0] + side[0], start[2] + side[2]), (start[0] - side[0], start[2] - side[2])
        self.start = (start, (0.0, math.degrees(math.atan2(way[0], way[2])), 0.0))
        self.grid = self.start_grid(start, way)
        if spec.finish_marker:
            self.add_finish_marker(start, side)
        # what MKDS has and MK64 does not
        self.loops, self.loop_road, self.cannons, self.cannon_targets = [], [], [], []
        self.hop_short_gaps = True  # MK64's karts carry over gaps CTR's clears only with a hop (Bowser's Castle's)
        self.physical_jumps = True
        self.level_flags = lev_patch.LEVEL_CONFIG_MK64_GRASS_SPEED
        self.patterns, self.overlays, self.far_mats = {}, {}, set()
        self.movers, self.mover_models, self.mover_patterns = [], {}, {}
        self.wall_models = set()  # flat mover models drawn at their own turn, not turned to the camera
        if spec.traffic:
            self.add_traffic()
        if spec.trains:
            self.add_trains()
            self.add_crossings()
        if spec.ferry:
            self.add_ferry()
            self.add_torch_particles()
            self.add_kiwano_fruit()
        if spec.rocks:
            self.add_rocks()
        if spec.piranhas:
            self.add_piranhas()
        if spec.cows:
            self.add_cows()
            self.add_moles()
        if name in SIGNS:
            self.add_signs()
        if name == 'yoshi_valley':
            self.add_egg()
            self.add_hedgehogs()
            self.add_valley_flags()
        if name == 'frappe_snowland':
            self.add_snowmen()
        if name == 'koopa_troopa_beach':
            self.add_crabs()
            self.add_seagulls()
        if name == 'sherbet_land':
            self.add_penguins()
        if name == 'luigi_raceway':
            self.add_balloon()
        if name == 'rainbow_road':
            self.add_chain_chomps()
            self.add_neon_signs()
        if name == 'banshee_boardwalk':
            self.add_boardwalk_bats()
            self.add_boardwalk_fish()
            self.add_boardwalk_ghosts()
        if name == 'bowsers_castle':
            self.add_thwomps()
            self.add_statue_flames()
        if name in ('luigi_raceway', 'mario_raceway', 'royal_raceway'):
            self.add_start_balloons()
        self.add_sky_sprites()
        self.sea_colour = self.below_horizon = self.shortcut_opening = None
        self.credit = 'Nintendo, converted by Decrypt'
        self.game = 'Mario Kart 64'

    def world(self, p):
        return np.array(p, float) * self.scale

    def add_finish_marker(self, start, side):
        """An overhead checkered marker for a course without a converted finish sign."""
        m = Material()
        m.name = m.tex = 'finish_checker'
        m.pal, m.tex0 = None, self.textures
        m.width, m.height = 32, 8
        m.texmtx, m.teximage, m.polygon_attr = (1.0, 1.0, 0.0, 0.0), 0, (31 << 16) | (1 << 6)
        y, x = np.indices((m.height, m.width))
        checker = (x // 4 + y // 4) % 2
        colors = np.array([(27, 52, 64, 255), (235, 222, 168, 255)], dtype=np.uint8)
        self.textures.images[m.tex] = colors[checker]
        mi = len(self.mats)
        self.mats.append(m)
        up = self.world((0, 1, 0))
        left, right = start - side, start + side

        def panel(points, uv):
            corners = [(p, st, (255, 255, 255), None) for p, st in zip(points, uv)]
            self.triangles.extend((mi, tuple(corners[i] for i in face)) for face in ((0, 1, 2), (0, 2, 3)))

        panel([left + 60 * up, right + 60 * up, right + 80 * up, left + 80 * up],
              ((0, 7), (31, 7), (31, 0), (0, 0)))
        across = side / np.linalg.norm(side) * (2 * self.scale)
        along = np.array((-across[2], 0, across[0]))
        ground = [t for t in self.kcl if t[3][1] > 0.3 and kcl_type(t[4]) != FALL]
        for point in (left, right):
            base = point.copy()
            hit = ground_under(base[0], base[2], base[1] + 20 * self.scale, ground)
            if hit is not None:
                base[1] = hit[0]
            top = point + 64 * up
            for width in (across, along):
                panel([base - width, base + width, top + width, top - width],
                      ((1, 2), (2, 2), (2, 1), (1, 1)))

    def start_grid(self, start, way):
        """Project the Grand Prix spawn positions into the converter's start-line coordinates."""
        # func_8003C0F0 centers Turnpike's grid at world X=0 and uses world +Z for all rows.
        center = start.copy()
        if self.spec.grid_x is not None:
            center[0] = self.spec.grid_x * self.scale
        side = np.array([-way[2], 0.0, way[0]])
        grid = []
        for i in range(8):
            offset = self.world((GRID_SIDE if i % 2 == 0 else -GRID_SIDE, 0, GRID_FIRST + GRID_STEP * i))
            delta = center + offset - start
            grid.append((float(delta @ side), -float(delta @ way)))
        return grid

    # ---- drawn
    def material(self, state, mode, two_sided):
        tex = self.data.texture(state)
        if tex is None:
            return None
        key, image, (cms, cmt), (masks, maskt) = tex
        rs, ms = wrap_bits(cms, masks)
        rt, mt = wrap_bits(cmt, maskt)
        if state['mode'] in (mk64.RM_XLU, mk64.RM_XLU_DECAL):
            mode = XLU
        elif state['mode'] == mk64.RM_TEX_EDGE:
            mode = EDGE
        two_sided = two_sided or not state['geometry'] & mk64.G_CULL_BACK
        mkey = (key, rs, rt, ms, mt, mode, two_sided)
        if mkey not in self.material_index:
            m = Material()
            m.name = f'm{len(self.mats):03d}'
            # named by everything that picks its texels: the segment too (Bowser's Castle's bush sprite is 0x03009000,
            # its brick 0x05009000) and the palette
            palette = '' if key[5] is None else f'_p{key[5]:08x}{key[6]}'
            m.tex, m.pal, m.tex0 = f't{key[0]:08x}_{key[1]}{key[2]}_{key[3]}x{key[4]}{palette}', None, self.textures
            if mode == OPA and np.any(image[..., 3] != 255):
                # A texture can appear in opaque and cutout passes with different alpha.
                m.tex += '_opaque'
                image = image.copy()
                image[..., 3] = 255
            self.textures.images[m.tex] = image
            m.width, m.height = image.shape[1], image.shape[0]
            m.texmtx = (1.0, 1.0, 0.0, 0.0)
            m.teximage = (rs << 16) | (rt << 17) | (ms << 18) | (mt << 19)
            m.polygon_attr = ((16 if mode == XLU else 31) << 16) | (int(two_sided) << 6)
            self.material_index[mkey] = len(self.mats)
            self.mats.append(m)
        return self.material_index[mkey]

    def add_list(self, address, mode, two_sided, drawn, seen, rise=0, views=None, opaque_entries=None, view=None, skip=None):
        opaque = {}
        previous_state = None
        skip_set = self.spec.skip if skip is None else skip
        for order, (vs, state) in enumerate(self.data.run(address, skip=skip_set)):
            if state is not previous_state:
                mi = self.material(state, mode, two_sided)
                section_face = (
                    views is not None and mi is not None and state['mode'] == mk64.RM_OPA
                    and mode != XLU and np.all(self.textures.images[self.mats[mi].tex][..., 3] == 255)
                )
                previous_state = state
            if mi is None:
                continue
            if section_face:
                points = tuple(v[0] for v in vs)
                face = min(points[i:] + points[:i] for i in range(3))
                opaque.setdefault((rise, face), (mi, order))
            source_face = (tuple(id(v) for v in vs), rise, self.mats[mi].tex if section_face else None)
            if source_face in seen:
                continue
            seen.add(source_face)
            # an N64 texture coordinate is in 1/32 texels, at G_TEXTURE's scale (0xffff: one)
            ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536)
            # Sections sometimes use separate vertex records for the same face.
            # Preserve winding, texture coordinates, colours and distinct passes.
            corners = tuple((p, st, c[:3]) for p, st, c, _ in vs)
            key = (mi, rise, ks, kt, min(corners[i:] + corners[:i] for i in range(3)))
            draw_only = mode != XLU and all(v[3] == NO_COLLISION_FLAG for v in vs)
            if key in drawn:
                if draw_only and not drawn[key][1]:
                    self.draw_only_ground.append((mi, drawn[key][0]))
                    drawn[key] = drawn[key][0], True
                continue
            tri = []
            for p, st, c, _ in vs:
                x, y, z = self.course_corners.get(p, p) if mode != XLU else p
                tri.append((self.world((x, y + rise, z)), (st[0] / 32 * ks, st[1] / 32 * kt), c[:3], None))
            drawn[key] = tri, draw_only
            self.triangles.append((mi, tri))
            if section_face:
                opaque_entries[id(tri)] = rise, face
            if draw_only:
                self.draw_only_ground.append((mi, tri))
        for face, (mi, order) in opaque.items():
            views[face][mi][view] = order

    def far_lod_dls(self):
        """Find view-exclusive far-LOD sub-display-lists that substitute for high-detail section lists.
        MK64 draws nearby sections with their collision display lists and distant sections with coarser
        meshes (which cut across hills, road edges and openings such as Koopa Troopa Beach's cave).
        Merging both into CTR's single mesh leaves coarse geometry floating over the drivable surface."""
        sec_dls = {struct.unpack_from('>I', self.data.seg[mk64.SEG6], self.spec.sections[0] + 8 * i)[0]
                   for i in range(self.spec.sections[1])}
        sec_dls |= {a for a, _ in self.spec.collide}
        dl_views = defaultdict(set)
        dl_tris = {}
        for li, (seg, offset, count, mode, _, _) in enumerate(self.spec.lists):
            if mode == XLU:
                continue
            for i in range(count):
                vdl = n64.u32(self.data.seg[seg], offset + 4 * i)
                s, off = vdl >> 24, vdl & 0xffffff
                buf = self.data.seg[s]
                pos = off
                while pos + 8 <= len(buf):
                    w0, w1 = struct.unpack_from('>II', buf, pos)
                    pos += 8
                    op = w0 >> 24
                    if op == 0xb8:  # G_ENDDL
                        break
                    if op == 0x06:  # G_DL
                        if w1 not in self.spec.skip:
                            dl_views[w1].add((li, i))
                            if w1 not in dl_tris:
                                tris = []
                                for vs, _ in self.data.run(w1, skip=self.spec.skip):
                                    pts = np.array([v[0] for v in vs], float)
                                    n = np.cross(pts[1] - pts[0], pts[2] - pts[0])
                                    nl = np.linalg.norm(n)
                                    if nl > 1e-6:
                                        tris.append((pts, n / nl))
                                dl_tris[w1] = tris
                        if (w0 >> 16) & 0xff:  # branch
                            break
        grid = defaultdict(list)
        sec_verts = set()
        for dl in sec_dls:
            if dl not in dl_views:
                continue
            vset = dl_views[dl]
            for pts, n in dl_tris.get(dl, ()):
                for p in pts:
                    sec_verts.add(tuple(np.round(p, 1)))
                lo, hi = pts.min(0), pts.max(0)
                for gx in range(int(lo[0] // 128), int(hi[0] // 128) + 1):
                    for gz in range(int(lo[2] // 128), int(hi[2] // 128) + 1):
                        grid[gx, gz].append((pts, n, vset))

        def tri_y(pts, x, z):
            a, b, c = pts[0], pts[1], pts[2]
            v0 = np.array((c[0] - a[0], c[2] - a[2]))
            v1 = np.array((b[0] - a[0], b[2] - a[2]))
            v2 = np.array((x - a[0], z - a[2]))
            d00, d01, d11, d20, d21 = v0 @ v0, v0 @ v1, v1 @ v1, v2 @ v0, v2 @ v1
            denom = d00 * d11 - d01 * d01
            if abs(denom) < 1e-9:
                return None
            v = (d11 * d20 - d01 * d21) / denom
            w = (d00 * d21 - d01 * d20) / denom
            u = 1.0 - v - w
            if u >= -0.01 and v >= -0.01 and w >= -0.01:
                return u * a[1] + w * b[1] + v * c[1]
            return None

        far_lods = set()
        for dl, vset in dl_views.items():
            if dl in sec_dls:
                continue
            tris = dl_tris.get(dl, ())
            if not tris:
                continue
            disjoint_hits, covis_hits = 0, 0
            for pts, n in tris:
                cx, cy, cz = pts.mean(0)
                hit_disj, hit_covis = False, False
                for spts, sn, svset in grid.get((int(cx // 128), int(cz // 128)), ()):
                    if n @ sn < 0.7:
                        continue
                    sy = tri_y(spts, cx, cz)
                    if sy is not None and abs(sy - cy) < 80:
                        if vset & svset:
                            hit_covis = True
                        else:
                            hit_disj = True
                if hit_disj and not hit_covis:
                    disjoint_hits += 1
                elif hit_covis:
                    covis_hits += 1
            if disjoint_hits > 0 and covis_hits == 0:
                far_lods.add(dl)

        # Also catch non-section far-LOD substitutes (such as Yoshi Valley's coarse cliffs):
        # two non-section DLs drawn in disjoint views whose same-facing triangles overlap in 3D.
        # Keep the higher-detail mesh (more vertices stitched to section geometry, more triangles,
        # fuller vertical span) and skip the coarser or duplicate substitute.
        rem = [dl for dl in dl_views if dl not in sec_dls and dl not in far_lods and dl_tris.get(dl)]
        rgrid = defaultdict(list)
        for dl in rem:
            for pts, n in dl_tris[dl]:
                lo, hi = pts.min(0), pts.max(0)
                for gx in range(int(lo[0] // 128), int(hi[0] // 128) + 1):
                    for gz in range(int(lo[2] // 128), int(hi[2] // 128) + 1):
                        rgrid[gx, gz].append((dl, pts, n))
        detail = {}
        for dl in rem:
            tris = dl_tris[dl]
            shared = len({tuple(np.round(p, 1)) for pts, _ in tris for p in pts} & sec_verts)
            ys = [p[1] for pts, _ in tris for p in pts]
            detail[dl] = (shared, len(tris), max(ys) - min(ys), -dl)
        pairs = set()
        for dl in rem:
            vset = dl_views[dl]
            for pts, n in dl_tris[dl]:
                cx, cy, cz = pts.mean(0)
                for odl, opts, on in rgrid.get((int(cx // 128), int(cz // 128)), ()):
                    if odl <= dl or (vset & dl_views[odl]) or n @ on < 0.7:
                        continue
                    sy = tri_y(opts, cx, cz)
                    if sy is not None and abs(sy - cy) < 80:
                        pairs.add((dl, odl))
        for a, b in pairs:
            far_lods.add(b if detail[a] > detail[b] else a)
        return far_lods

    def draw(self):
        drawn = {}  # identical oriented faces are drawn once across section lists
        seen = set()  # several section lists can call the same display list
        views = defaultdict(lambda: defaultdict(dict))
        opaque_entries = {}
        skip = set(self.spec.skip) | self.far_lod_dls()
        if self.spec.water is not None:
            self.add_list(self.spec.water, XLU, True, drawn, seen, skip=skip)
            self.water_mats.update(mi for mi, _ in self.triangles)
        for seg, offset, count, mode, two_sided, rise in self.spec.lists:
            for i in range(count):
                self.add_list(n64.u32(self.data.seg[seg], offset + 4 * i), mode, two_sided, drawn, seen, rise,
                              views, opaque_entries, (seg, offset, i), skip=skip)
        for address, mode, two_sided in self.spec.draw:
            self.add_list(address, mode, two_sided, drawn, seen, skip=skip)
        # Blended surfaces do not need the near-road tessellation density.
        self.water_mats.update(mi for mi, mat in enumerate(self.mats) if (mat.polygon_attr >> 16) & 31 == 16)
        # MK64 shows one section/direction list at a time. When these lists swap
        # the texture on the same opaque face, keep the most common variant in
        # CTR's single mesh. Transparent and decal passes can coexist.
        overlaps = {face: audiences for face, audiences in views.items()
                    if len({self.mats[mi].tex for mi in audiences}) > 1}
        if overlaps:
            present = defaultdict(set)
            faces = []
            for mi, tri in self.triangles:
                face = opaque_entries.get(id(tri))
                if mi in overlaps.get(face, ()):
                    present[face].add(mi)
                    faces.append(face)
                else:
                    faces.append(None)
            chosen = {face: max(sorted(materials), key=lambda mi: len(overlaps[face][mi]))
                      for face, materials in present.items()}
            self.triangles = [entry for face, entry in zip(faces, self.triangles)
                              if face is None or entry[0] == chosen[face]]
        self.trim_draw_only_overlaps()
        self.clip_section_overlaps(opaque_entries, views)

    def trim_draw_only_overlaps(self, collision=()):
        """Keep the original road where a raised, display-only copy repeats its material."""
        draw_only = {id(tri) for _, tri in self.draw_only_ground}
        supported = {frozenset(tuple(p) for p in t[:3]): kcl_type(t[4]) for t in collision
                     if kcl_type(t[4]) not in (WALL, FALL) and t[3][1] > 0}
        cells = defaultdict(list)
        axes = (2, 0)  # upward triangles wind counterclockwise in Z,X
        gap = ROAD_OVERLAY_GAP * self.scale
        min_up = 0.75 if supported else 0.9

        def footprint(points):
            low = points.min(0) // 256
            high = points.max(0) // 256
            return [(x, z) for x in range(int(low[0]), int(high[0]) + 1)
                    for z in range(int(low[2]), int(high[2]) + 1)]

        surfaces = {}
        for index, (mi, tri) in enumerate(self.triangles):
            material = self.mats[mi]
            if (material.polygon_attr >> 16) & 31 != 31 or np.any(self.textures.images[material.tex][..., 3] != 255):
                continue
            points = np.array([v[0] for v in tri])
            n = np.cross(points[1] - points[0], points[2] - points[0])
            if n[1] <= 0 or n[1] < np.linalg.norm(n) * min_up:
                continue
            texture = material.tex if supported else mi
            keys = [(texture, x, z) for x, z in footprint(points)]
            surfaces[index] = points, n / n[1], keys
            surface = supported.get(frozenset(tuple(p) for p in points)) if supported else None
            if supported and surface is None:
                # Section variants can repeat a slope without marking it as draw-only.
                draw_only.add(id(tri))
            if id(tri) not in draw_only and (not supported or surface in ROAD_KINDS):
                for key in keys:
                    cells[key].append(index)

        replacements = {}
        for index, (points, normal, keys) in surfaces.items():
            mi, tri = self.triangles[index]
            if id(tri) not in draw_only:
                continue
            poly = [dict(pos=p, uv=np.asarray(uv), col=np.asarray(c)) for p, uv, c, _ in tri]
            pieces = [poly]
            min_area = max(ROAD_COPY_MIN_AREA * self.scale ** 2, area(poly) * ROAD_COPY_MIN_SHARE) if supported else 1e-6
            highest = -FLOOR_MATCH_MIN * self.scale if supported else gap
            for other in sorted({i for key in keys for i in cells[key]}):
                base, base_normal = surfaces[other][:2]
                # Against collision, any face without a collision twin counts as a copy, so it must also lie
                # parallel to the road it repeats. A slope rising out of the ground (a rock's foot in the
                # sand, a bank from a lawn) is near the ground only along its foot: cutting that strip away
                # opened a slit down to the ground (Koopa Troopa Beach's rocks).
                if supported and np.dot(normal, base_normal) < COPY_PARALLEL * np.linalg.norm(normal) * np.linalg.norm(base_normal):
                    continue
                if supported:
                    offsets = points[:, None, (0, 2)] - base[None, :, (0, 2)]
                    shared_edge = np.any(np.max(np.abs(offsets), axis=2) <= SEAM * self.scale, axis=1)
                    if np.count_nonzero(shared_edge) < 2:
                        continue
                cutter = [dict(pos=p, delta=np.array([normal @ (p - points[0])])) for p in base]
                cutter = clip(clip(cutter, 'delta', 0, -gap, True), 'delta', 0, highest, False)
                if len(cutter) >= 3:
                    pieces = [part for piece in pieces
                              for part in subtract_face(piece, [v['pos'] for v in cutter], axes, min_area)]
                if not pieces:
                    break
            if len(pieces) != 1 or pieces[0] is not poly:
                replacements[index] = [(mi, [(v['pos'], v['uv'], v['col'], None) for v in t])
                                       for piece in pieces for t in fan(piece) if area(t) > 1e-6]
        self.triangles = [entry for i, original in enumerate(self.triangles)
                          for entry in replacements.get(i, (original,))]

    def clip_section_overlaps(self, opaque_entries, views):
        """Bake overlapping opaque section faces into a mesh with one layer per surface."""
        planes = defaultdict(list)
        for index, (mi, tri) in enumerate(self.triangles):
            if id(tri) not in opaque_entries:
                continue
            rise, face = opaque_entries[id(tri)]
            p = np.array(face, dtype=np.int64)
            p[:, 1] += rise
            n = np.cross(p[1] - p[0], p[2] - p[0])
            divisor = math.gcd(*n)
            if not divisor:
                continue
            n //= divisor
            audience = views[rise, face].get(mi, ())
            if audience:
                planes[tuple(n), int(n @ p[0])].append((index, mi, tri, audience))

        replacements = {}
        for (normal, _), faces in planes.items():
            if len({self.mats[mi].tex for _, mi, _, _ in faces}) < 2:
                continue
            axis = max(range(3), key=lambda i: abs(normal[i]))
            axes = ((axis + 1) % 3, (axis + 2) % 3)
            if normal[axis] < 0:
                axes = axes[::-1]
            candidates = []
            for index, mi, tri, audience in faces:
                bounds = np.array([v[0][list(axes)] for v in tri])
                candidates.append((index, mi, tri, audience, bounds.min(0), bounds.max(0)))
            candidates.sort(key=lambda f: (-len(f[3]), f[1], f[0]))
            original = {i: [dict(pos=p, uv=np.asarray(uv), col=np.asarray(c)) for p, uv, c, _ in tri]
                        for i, _, tri, _, _, _ in candidates}
            remaining = {i: [poly] for i, poly in original.items()}
            for i, (index, mi, _, audience, low, high) in enumerate(candidates):
                for other_index, other, _, other_audience, other_low, other_high in candidates[:i]:
                    if self.mats[mi].tex == self.mats[other].tex:
                        continue
                    if np.any(high <= other_low) or np.any(other_high <= low):
                        continue
                    # For co-visible opaque primitives, the first write owns the depth tie.
                    # Keep both if the order differs across common views.
                    common = audience.keys() & other_audience.keys()
                    order = {audience[view] < other_audience[view] for view in common}
                    if len(order) > 1:
                        continue
                    loser, winner, under, over = index, other_index, mi, other
                    if order == {True}:
                        loser, winner, under, over = other_index, index, other, mi
                    if (self.mats[under].polygon_attr & 0x40) and not (self.mats[over].polygon_attr & 0x40):
                        continue  # the cutter would leave the surface open from behind
                    # Only cut where the winning geometry still exists. Overlap
                    # preferences across different views need not form a total order.
                    for cutter in remaining[winner]:
                        positions = [v['pos'] for v in cutter]
                        remaining[loser] = [part for piece in remaining[loser]
                                            for part in subtract_face(piece, positions, axes, self.scale ** 2)]
            for index, mi, _, _, _, _ in candidates:
                pieces = remaining[index]
                poly = original[index]
                if len(pieces) == 1 and pieces[0] is poly:
                    continue
                replacements[index] = [(mi, [(v['pos'], v['uv'], v['col'], None) for v in t])
                                       for piece in pieces for t in fan(piece) if area(t) > 1e-6]
        self.triangles = [entry for i, original in enumerate(self.triangles)
                          for entry in replacements.get(i, (original,))]

    def add_foliage(self):
        """Trees and cacti, where spawn_foliage puts them: each a flat picture MK64 turns to the camera, drawn here as
        two crossed ones, seen from both sides, standing on the ground under its spawn; where there is ground, its
        trunk is a pillar a kart stops against (the actor's boundingBoxSize and height)."""
        foliage = self.spec.foliage
        if foliage is None:
            return
        self.data.load_actor_textures(foliage.textures)
        ground = [t for t in self.kcl if t[3][1] > 0.3]
        seg6 = self.data.seg[mk64.SEG6]
        models = {}
        for i in range(foliage.count):
            x, y, z, kind = struct.unpack_from('>3hH', seg6, foliage.spawns + 8 * i)
            if x == -0x8000:
                break
            spec = foliage.kinds.get(kind, foliage.kinds.get(None))
            if spec is None:
                continue
            address, tlut, radius, height = spec
            if address not in models:
                state = mk64.RSP().state
                if tlut is not None:
                    state['tlut'] = (tlut, 256)
                models[address] = list(self.data.run(address, mk64.RSP(state)))
            pos = self.world((x, y, z))
            found = ground_under(pos[0], pos[2], pos[1] + FOLIAGE_ABOVE_GROUND, ground)
            if found is not None:
                pos[1] = found[0]
                self.kcl += pillar(pos, radius * self.scale, height * self.scale)
            for turn in (0.0, 90.0):
                for vs, state in models[address]:
                    mi = self.material(state, EDGE, True)
                    if mi is None:
                        continue
                    ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536)
                    self.triangles.append((mi, [(pos + rotate_y(self.world(p), turn), (st[0] / 32 * ks, st[1] / 32 * kt), c[:3], None) for p, st, c, _ in vs]))

    # ---- what moves (src/actors, src/cpu_vehicles_camera_path/vehicle_utils.inc.c)
    def actor_model(self, lists, scale, rsp=None):
        """An actor's display lists run as its render function calls them, in world units about its origin, as
        a mover's model: (materials, triangles). One list's state carries to the next, as a box truck's cargo list
        only loads the texture its body list draws the box with. What is drawn without a texture shows its vertex colours."""
        mats, index, tris = [], {}, []
        rsp = rsp or mk64.RSP()
        for entry in lists:
            address, at = entry if isinstance(entry, tuple) else (entry, (0.0, 0.0, 0.0))  # a part drawn at an offset
            for vs, state in self.data.run(address, rsp):
                mi = self.material(state, OPA, False)
                key = mi if mi is not None else ('plain', not state['geometry'] & mk64.G_CULL_BACK)
                if key not in index:
                    if mi is not None:
                        m = self.mats[mi]
                    else:
                        m = Material()
                        m.name, m.tex, m.pal, m.tex0 = f'plain{len(mats)}', None, None, self.textures
                        m.width = m.height = 4
                        m.texmtx, m.teximage = (1.0, 1.0, 0.0, 0.0), 0
                        m.polygon_attr = (31 << 16) | (int(key[1]) << 6)
                    index[key] = len(mats)
                    mats.append(m)
                ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536) if state.get('texture') else (0.0, 0.0)
                lit = state['geometry'] & mk64.G_LIGHTING
                tris.append((index[key], [(tuple(self.world((np.array(p, float) + at) * scale)), (st[0] / 32 * ks, st[1] / 32 * kt), lit_colour(c, state) if lit else c[:3], None)
                                          for p, st, c, _ in vs]))
        return mats, tris

    def vehicle_path(self, offset):
        """A vehicle path in MK64 units, x and z (generate_2d_path: a quadratic B-spline through the path's points,
        its last point dropped, a point every VEHICLE_PATH_GAP of the way, stored as 16-bit integers)."""
        src = [np.array(p, float)[[0, 2]] for p in self.path_points(offset)][:-1]
        count = len(src)
        out, run, last = [], 0.0, src[0]
        for i in range(count):
            a, b, c = src[i], src[(i + 1) % count], src[(i + 2) % count]
            step = 0.05 / (np.linalg.norm(b - a) + np.linalg.norm(c - b))
            j = 0.0
            while j <= 1.0:
                p = (1 - j) * 0.5 * (1 - j) * a + ((1 - j) * j + 0.5) * b + j * 0.5 * j * c
                run += float(np.linalg.norm(p - last))
                last = p
                if run > VEHICLE_PATH_GAP or (i == 0 and j == 0.0):
                    out.append(np.trunc(p))
                    run = 0.0
                j += step
        return out

    def ground_cells(self):
        """The course's ground, by 256-unit squares: for ground_under."""
        cells = {}
        for t in self.kcl[:self.ground_triangles]:
            if t[3][1] > 0.3:
                xs, zs = [v[0] for v in t[:3]], [v[2] for v in t[:3]]
                for gx in range(int(min(xs) // 256), int(max(xs) // 256) + 1):
                    for gz in range(int(min(zs) // 256), int(max(zs) // 256) + 1):
                        cells.setdefault((gx, gz), []).append(t)
        return cells

    def add_trains(self):
        """Kalimari Desert's two trains (TRAIN_CARS): each car on the vehicle path at the train's speed, so many points
        ahead of the one behind; a kart one touches is thrown, as MK64's tumbles."""
        path = self.vehicle_path(TRAIN_PATH)
        count = len(path)
        cells = self.ground_cells()
        start = self.world((path[0][0], 2000.0, path[0][1]))
        found = ground_under(start[0], start[2], start[1], cells.get((int(start[0] // 256), int(start[2] // 256)), ()))
        height = found[0] if found is not None else 0.0
        route = Lane([self.world((p[0], 0.0, p[1])) + (0.0, height, 0.0) for p in path], True)
        for train in range(TRAINS):
            point = (train * count // TRAINS + TRAIN_START) % count
            for car_type, (name, cars, ahead, lists, wheels, turn, length, width) in enumerate(TRAIN_CARS):
                key = (name, False, None)
                if key not in self.mover_models:
                    self.mover_models[key] = self.actor_model(lists, 1.0)
                for wheel, _ in wheels:
                    if wheel_key(wheel) not in self.mover_models:
                        self.mover_models[wheel_key(wheel)] = self.actor_model([TRAIN_WHEELS_TEXTURE, wheel], 1.0)
                tall = max(v[0][1] for _, t in self.mover_models[key][1] for v in t) / 2
                for _ in range(cars):
                    point = (point + ahead) % count
                    self.movers.append({'key': key, 'spec': mkds_movers.Mover(name, (mkds_movers.PATH, mkds_movers.LOOP), mkds_movers.BLAST, 0, mkds_movers.FACE_PATH),
                                        'pos': route.points[point], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': route,
                                        'settings': [0] * 8, 'over': 0.0, 'id': None, 'on_ground': True,
                                        'world_speed': TRAIN_SPEED * VEHICLE_UPDATES * self.scale,
                                        'wheels': [(wheel_key(wheel), self.world(at), turn_rate(turn)) for wheel, at in wheels],
                                        'hit': (width * self.scale, tall, length * self.scale)})
                    if car_type == 0:
                        self.add_vehicle_exhaust(self.movers[-1], [(0, 65, 25)], 167, 1250)

    def add_rocks(self):
        """Choco Mountain's falling rocks, run a tick at a time on the course's collision (ROCK_SPAWNS), their places
        handed to Mover.c as keys, hidden while they wait; each rolls as it goes."""
        seg6 = self.data.seg[mk64.SEG6]
        floors = [t for t in self.kcl[:self.ground_triangles] if t[3][1] > 0.3]
        walls = [t for t in self.kcl[:self.ground_triangles] if abs(t[3][1]) <= 0.3]
        fall = self.spec.fall * self.scale
        size, deep = ROCK_SIZE * self.scale, ROCK_DEEP * self.scale
        key = ('falling_rock', False, None)
        self.mover_models[key] = self.actor_model([ROCK_LIST], 1.0)
        for i in range(len(ROCK_WAIT)):
            x, y, z, kind = struct.unpack_from('>3hH', seg6, ROCK_SPAWNS + 8 * i)
            if x == -0x8000:
                break
            pos, speed = self.world((x, y + ROCK_ABOVE, z)), np.zeros(3)
            ticks = []
            while pos[1] >= fall and len(ticks) < ROCK_MOST_TICKS:
                ticks.append(pos.copy())
                fell = max(speed[1] - ROCK_FALL * self.scale, -ROCK_FASTEST * self.scale)
                speed[1] = fell
                pos = pos + speed
                found = ground_under(pos[0], pos[2], pos[1] + size, floors)
                if found is not None:
                    n = np.array(found[1][3], float)
                    depth = (pos[1] - found[0]) * n[1] - size  # how far the ball's surface is past the ground
                    if depth < 0:
                        pos, speed = rock_bounce(pos, speed, n, depth, deep, fell)
                for wall in walls:
                    n = np.array(wall[3], float)
                    depth = float((pos - np.array(wall[0], float)) @ n) - size
                    if -2 * size < depth < 0 and inside_triangle(pos, wall):
                        if n[1] == 0.0:
                            speed[1] *= -ROCK_LEAP  # the game only turns it round against an upright wall
                        else:
                            pos, speed = rock_bounce(pos, speed, n, depth, deep, fell)
                        break
            ticks += [None] * ROCK_WAIT[kind]
            self.movers.append({'key': key, 'spec': mkds_movers.Mover('falling_rock', (mkds_movers.KEYS, None), mkds_movers.SQUISH, flags=mkds_movers.ROLL),
                                'pos': ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8,
                                'over': 0.0, 'id': None, 'tracks': [mkds_motion.Track(ticks)], 'hit': (size, size, size)})

    def add_piranhas(self):
        """The course's piranha plants (PIRANHA_TEXTURES): a picture whose frames play on its clock, standing where
        it spawns; a kart stops against it, and one with the mask knocks it away for good."""
        spawns, address = self.spec.piranhas
        before = self.spec.foliage.textures if self.spec.foliage else []
        self.data.load_actor_textures(before + [(o, PIRANHA_TEXTURE_SIZE) for o in PIRANHA_TEXTURES])
        first = (mk64.SEG3 << 24) + mk64.COURSE_ACTOR_TEXTURES + PIRANHA_TEXTURE_SIZE * len(before)
        frames = []
        for f in range(len(PIRANHA_TEXTURES)):
            rsp = mk64.RSP()
            rsp.state = dict(rsp.state, tmem={0: (first + PIRANHA_TEXTURE_SIZE * f, mk64.FMT_CI, 1, 1)})  # the render function's gDPLoadTextureBlock
            frames.append(self.actor_model([address], 1.0, rsp))
        key = ('piranha_plant', False, None)
        mats, tris = frames[0]
        self.mover_models[key] = (mats, tris)
        self.mover_patterns[key] = (FramePattern({m.name: [model[0][i].tex for model in frames] for i, m in enumerate(mats)}), None)  # a frame a key
        tall = max(v[0][1] for _, t in tris for v in t)
        seg6 = self.data.seg[mk64.SEG6]
        cells = self.ground_cells()
        size = PIRANHA_SIZE * self.scale
        for i in range(64):
            x, y, z, _ = struct.unpack_from('>3hH', seg6, spawns + 8 * i)
            if x == -0x8000:
                break
            pos = self.world((x, y, z))
            found = ground_under(pos[0], pos[2], pos[1] + FOLIAGE_ABOVE_GROUND, cells.get((int(pos[0] // 256), int(pos[2] // 256)), ()))
            if found is not None:
                pos[1] = found[0]
            track = mkds_motion.Track([pos] * len(PIRANHA_TICKS), gates=[(0, PIRANHA_NEAR * self.scale, 0, pos)], pattern=PIRANHA_TICKS)
            self.movers.append({'key': key, 'spec': mkds_movers.Mover('piranha_plant', (mkds_movers.KEYS, None), 0, flags=mkds_movers.SOLID),
                                'pos': pos, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'tracks': [track],
                                'over': 0.0, 'id': None, 'struck': mkds_movers.KNOCK_GONE, 'hit': (size, tall / 2, size)})

    def add_cows(self):
        """Moo Moo Farm's cows (COW_LISTS): pictures turned to the camera, standing where they spawn."""
        self.data.load_actor_textures(self.spec.foliage.textures + [(o, PIRANHA_TEXTURE_SIZE) for o in COW_TEXTURES])
        seg6 = self.data.seg[mk64.SEG6]
        for i in range(64):
            x, y, z, kind = struct.unpack_from('>3hH', seg6, COW_SPAWNS + 8 * i)
            if x == -0x8000:
                break
            key = (f'cow{kind + 1}', False, None)
            if key not in self.mover_models:
                self.mover_models[key] = self.actor_model([COW_SETUP, COW_LISTS[kind]], 1.0)
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.STILL,), 0), 'pos': self.world((x, y, z)),
                                'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None})

    def add_signs(self):
        """The course's Mario or Wario signs (SIGNS), turning about their posts."""
        address, places, solid = SIGNS[self.name]
        key = ('sign', False, None)
        self.mover_models[key] = self.actor_model([address], 1.0)
        tall = max(v[0][1] for _, t in self.mover_models[key][1] for v in t)
        post = SIGN_POST * self.scale
        for at in places:
            mover = {'key': key, 'spec': mkds_movers.Mover('sign', (mkds_movers.SPIN, 1, SIGN_TURN), 0, flags=mkds_movers.SOLID if solid else 0),
                     'pos': self.world(at), 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None}
            if solid:
                mover.update(struck=mkds_movers.KNOCK_GONE, hit=(post, tall / 2, post))
            self.movers.append(mover)

    def add_palms(self):
        """Koopa Troopa Beach's palm trees (PALMS): part of the course, as they never move, standing on the ground under
        their spawns, their light baked (ACTOR_LIGHT); where there is ground, the trunk is a pillar."""
        seg6 = self.data.seg[mk64.SEG6]
        ground = [t for t in self.kcl if t[3][1] > 0.3]
        models = {}
        for i in range(256):
            x, y, z, kind = struct.unpack_from('>3hH', seg6, PALM_SPAWNS + 8 * i)
            if x == -0x8000:
                break
            if kind not in models:
                trunk, top = PALMS[kind]
                rsp = mk64.RSP()
                rsp.state = dict(rsp.state, geometry=rsp.state['geometry'] | mk64.G_LIGHTING)
                drawn = list(self.data.run(trunk, rsp))
                rsp.state = dict(rsp.state, geometry=rsp.state['geometry'] & ~mk64.G_CULL_BACK)
                models[kind] = drawn + list(self.data.run(top, rsp))
            pos = self.world((x, y, z))
            found = ground_under(pos[0], pos[2], pos[1] + FOLIAGE_ABOVE_GROUND, ground)
            if found is not None:
                pos[1] = found[0]
                self.kcl += pillar(pos, PALM_TRUNK[0] * self.scale, PALM_TRUNK[1] * self.scale)
            for vs, state in models[kind]:
                mi = self.material(state, EDGE, False)
                if mi is None:
                    continue
                lit = state['geometry'] & mk64.G_LIGHTING
                ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536)
                self.triangles.append((mi, [(pos + self.world(p), (st[0] / 32 * ks, st[1] / 32 * kt), lit_colour(c, state) if lit else c[:3], None) for p, st, c, _ in vs]))

    def add_jungle_trees(self):
        """D.K.'s Jungle Parkway's trees and palms (JUNGLE_TREES): part of the course, where they spawn."""
        seg6 = self.data.seg[mk64.SEG6]
        models = {}
        for i in range(256):
            x, y, z, kind, height = struct.unpack_from('>5h', seg6, JUNGLE_TREE_SPAWNS + 10 * i)
            if x == -0x8000:
                break
            kind &= 0xf
            if kind != JUNGLE_PALM_ID and kind not in JUNGLE_TREES:
                continue
            if kind not in models:
                models[kind] = list(self.data.run(JUNGLE_PALM if kind == JUNGLE_PALM_ID else JUNGLE_TREES[kind], mk64.RSP()))
            pos = self.world((x, height, z))
            for turn in ((0.0,) if kind == JUNGLE_PALM_ID else (0.0, 90.0)):
                for vs, state in models[kind]:
                    mi = self.material(state, EDGE, kind != JUNGLE_PALM_ID)
                    if mi is None:
                        continue
                    ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536)
                    self.triangles.append((mi, [(pos + rotate_y(self.world(p), turn), (st[0] / 32 * ks, st[1] / 32 * kt), c[:3], None) for p, st, c, _ in vs]))

    def add_egg(self):
        """Yoshi Valley's egg (EGG_AT): a tick at a time round its circle, as keys, spinning as it goes."""
        key = ('yoshi_egg', False, None)
        mats, tris = self.actor_model([EGG_LIST], 1.0, lit_rsp())  # render_actor_yoshi_egg sets G_LIGHTING
        turns = [360.0 * 2 * k / EGG_SPIN_TICKS * np.sign(EGG_SPIN) for k in range((EGG_SPIN_TICKS + 1) // 2)]  # a frame every other tick
        self.mover_models[key] = (mats, [(mi, [(*v[:4], np.array([rotate_y(v[0], a) for a in turns])) for v in tri]) for mi, tri in tris])
        centre = np.array(EGG_AT, float) + (0.0, 0.0, EGG_RADIUS)
        ticks = []
        for t in range(0x10000 // EGG_TURN + 1):
            a = (EGG_TURN * (t + 1) & 0xffff) * 2 * math.pi / 0x10000
            ticks.append(self.world(centre + (math.sin(a) * EGG_RADIUS, 0.0, math.cos(a) * EGG_RADIUS)))
        tall = max(v[0][1] for _, t in self.mover_models[key][1] for v in t)
        size = EGG_SIZE * self.scale
        spin = [(t * abs(EGG_SPIN) / 360.0) % 1.0 for t in range(len(ticks))]  # how far through its turning, a tick
        self.movers.append({'key': key, 'spec': mkds_movers.Mover('yoshi_egg', (mkds_movers.KEYS, None), mkds_movers.SQUISH),
                            'pos': ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0,
                            'id': None, 'tracks': [mkds_motion.Track(ticks, anim=spin)], 'struck': mkds_movers.BOUNCE, 'hit': (size, tall / 2, size)})

    def add_crossings(self):
        """Kalimari Desert's crossing signals (CROSSING_SIGNALS), their lamps keyed to where the trains run: the
        locomotives run update by update as update_vehicle_trains runs them, for a lap of the railroad."""
        path = self.vehicle_path(TRAIN_PATH)
        count = len(path)
        trains = []
        for train in range(TRAINS):
            index = (train * count // TRAINS + TRAIN_START + sum(cars * ahead for _, cars, ahead, *_ in TRAIN_CARS)) % count
            trains.append([np.array(path[index], float), index])
        on = [[], []]
        passed = 0
        while passed < count:
            near = [False, False]
            for t in trains:
                was = t[1]
                t[0], t[1] = follow_vehicle_path(path, t[0], t[1], TRAIN_SPEED)
                if t is trains[0]:
                    passed += (t[1] - was) % count
                share = t[1] / count
                for c, at in enumerate(CROSSING_FROM):
                    near[c] |= at - 0.1 < share < at + 0.01 * TRAIN_CARS_BEHIND + 0.01
            for c in (0, 1):
                on[c].append(near[c])
        lamps = []  # each crossing's list, a tick at a time: two ticks an update
        for c in (0, 1):
            timer, shown = 0, []
            for update in on[c]:
                for _ in range(mkds_movers.TICKS // VEHICLE_UPDATES):
                    if update:
                        timer = timer + 1 if timer < CROSSING_FLASH else 1
                        shown.append(1 if timer < CROSSING_FLASH // 2 else 2)
                    else:
                        timer = 0
                        shown.append(0)
            lamps.append(shown)
        for n, address in enumerate(CROSSING_LISTS):
            key = (f'crossing{n}', False, None)
            rsp = lit_rsp()
            rsp.state = dict(rsp.state, geometry=rsp.state['geometry'] & ~mk64.G_CULL_BACK)
            self.mover_models[key] = self.actor_model([address], 1.0, rsp)
            self.wall_models.add(key[0])  # flat, but it stands at its turn
            for at, turn, crossing in CROSSING_SIGNALS:
                place = self.world(at)
                ticks = [place if shown == n else None for shown in lamps[crossing]]
                self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), 0), 'pos': place,
                                    'rot': (0.0, float(turn), 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0,
                                    'id': None, 'tracks': [mkds_motion.Track(ticks)]})

    def add_actor_sprite(self, name, frames, half_width, half_height, *, mirror_s=False):
        """Send decoded source frames through the shared mover texture-pattern pipeline."""
        height, width = frames[0].shape[:2]
        m = Material()
        m.name, m.pal, m.tex0 = name, None, self.textures
        names = [f'{name}{i}' for i in range(len(frames))]
        self.textures.images.update(zip(names, frames))
        m.tex, m.width, m.height = names[0], width, height
        m.texmtx = (1.0, 1.0, 0.0, 0.0)
        m.teximage = (1 << 16) | (1 << 18) if mirror_s else 0
        m.polygon_attr = (31 << 16) | (1 << 6)
        u, v = float(width * (2 if mirror_s else 1)), float(height)
        x, y = half_width, half_height
        quad = [((-x, -y, 0.0), (0.0, v)), ((x, -y, 0.0), (u, v)),
                ((x, y, 0.0), (u, 0.0)), ((-x, y, 0.0), (0.0, 0.0))]
        white = (255.0, 255.0, 255.0)
        tris = [(0, [(*quad[i], white, None) for i in (0, 1, 2)]), (0, [(*quad[i], white, None) for i in (0, 2, 3)])]
        key = (name, False, None)
        self.mover_models[key] = ([m], tris)
        if len(names) > 1:
            self.mover_patterns[key] = (FramePattern({name: names}), None)
        return key

    def object_table(self, signature):
        """Locate a main-segment object table without assuming a regional ROM offset."""
        signature = bytes.fromhex(signature)
        rom = self.data.rom
        offset = rom.find(signature)
        if offset < 0 or rom.find(signature, offset + 1) >= 0:
            raise ValueError(f'MK64 object table {signature.hex()} must occur exactly once')
        return offset

    def ci8_sprite(self, palette_at, image_at, width=64, height=64):
        seg6 = self.data.seg[mk64.SEG6]
        palette = mk64.rgba16(seg6[palette_at:palette_at + 512])
        return mk64.decode_texture(seg6[image_at:image_at + width * height], mk64.FMT_CI, 1, width, height, palette)

    def add_snowmen(self):
        """Frappe's two-part snowmen use the shared burst and respawn reaction."""
        size = 3.2 * self.scale
        body = self.add_actor_sprite('snowman_body', [self.ci8_sprite(0x4b20, 0x5d20)], size, size)
        head = self.add_actor_sprite('snowman_head', [self.ci8_sprite(0x4b20, 0x4d20)], size, size)
        burst = self.add_actor_sprite('snowman_shards', [self.ci8_sprite(0x6d20, 0x6f20, 32, 32)], size, size)
        spawns = self.object_table(SNOWMAN_SPAWNS)
        for index in range(19):
            x, y, z, _ = struct.unpack_from('>4h', self.data.rom, spawns + 8 * index)
            body_at = len(self.movers)
            for key, lift, damage, reaction, hit in (
                (body, 3, mkds_movers.SPIN_DAMAGE, mkds_movers.BURST, (size, size, size)),
                (head, 8, 0, mkds_movers.BURST_HEAD, (0, 0, 0)),
            ):
                self.movers.append({
                    'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.STILL,), damage,
                                                        flags=mkds_movers.STRIKE_ON_HIT if damage else 0),
                    'pos': self.world((x, y + lift, z)), 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                    'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'struck': reaction, 'hit': hit,
                    'on_ground': True,
                })
            self.movers.append({'key': burst, 'spec': mkds_movers.Mover(burst[0], (mkds_movers.BURST_SPRITES,), 0),
                                'pos': self.world((x, y, z)), 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None,
                                'parent': self.movers[body_at], 'source_scale': self.scale})

    def add_hedgehogs(self):
        """Yoshi Valley's hedgehogs patrol between ROM endpoints and follow the trail floor."""
        size = 6.4 * self.scale
        key = self.add_actor_sprite('hedgehog', [self.ci8_sprite(0x14908, 0x14b08)], size, size)
        spawns = self.object_table(HEDGEHOG_SPAWNS)
        count = 15
        cells = self.ground_cells()
        for index in range(count):
            start = self.world(struct.unpack_from('>3h', self.data.rom, spawns + 8 * index))
            end = self.world(struct.unpack_from('>3h', self.data.rom, spawns + 8 * count + 6 * index))
            outward = self.ground_patrol(start, end, 0.5 + 0.1 * (index % 6), 6, 12, cells)
            ticks = outward + [outward[-1]] * 60 + outward[-2::-1] + [outward[0]] * 59
            self.add_patrol_sprite(key, mkds_motion.Track(ticks), 2 * self.scale)

    def ground_patrol(self, start, end, speed, lift, probe_height, cells):
        distance = np.linalg.norm((end - start)[[0, 2]])
        travel = max(1, round(distance / (speed * self.scale)))
        points = np.linspace(start, end, travel + 1)
        for pos in points:
            x, y, z = pos
            floor = ground_under(x, z, y + probe_height * self.scale,
                                 cells.get((int(x // 256), int(z // 256)), ()))
            pos[1] = (floor[0] if floor is not None else y) + lift * self.scale
        return list(points)

    def add_patrol_sprite(self, key, track, radius, *, struck=None):
        self.movers.append({
            'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), mkds_movers.SPIN_DAMAGE),
            'pos': track.ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None,
            'settings': [0] * 8, 'tracks': [track], 'over': 0.0, 'id': None,
            'hit': (radius, radius, radius), 'struck': struck,
        })

    def add_crabs(self):
        """Import the seven crab frames and every beach patrol from the ROM."""
        frames = [self.ci8_sprite(0xd628, 0xd828 + 4096 * frame) for frame in range(7)]
        size = 4.8 * self.scale
        key = self.add_actor_sprite('beach_crab', frames, size, size)
        spawns = self.object_table(BEACH_CRAB_SPAWNS)
        cells = self.ground_cells()
        for index in range(10):
            x, end_x, z, end_z = struct.unpack_from('>4h', self.data.rom, spawns + index * 8)
            start, end = self.world((x, 0, z)), self.world((end_x, 0, end_z))
            outward = self.ground_patrol(start, end, 0.8, 2.5, 40, cells)
            homeward = self.ground_patrol(end, start, 0.8, 2.5, 40, cells)
            ticks = outward[:-1] + [outward[-1]] * 60 + homeward[:-1] + [homeward[-1]] * 60
            pattern = [i // 3 % 4 for i in range(len(outward) - 1)] + [4 + i // 3 % 3 for i in range(60)]
            self.add_patrol_sprite(key, mkds_motion.Track(ticks, pattern=pattern * 2),
                                   1.5 * self.scale, struck=mkds_movers.KNOCK_CRAB)

    def object_spline(self, table):
        """Sample a closed MK64 cubic B-spline once per source update."""
        rom = self.data.rom
        count, = struct.unpack_from('>H', rom, table)
        points = np.frombuffer(rom, dtype='>i2', count=count * 4, offset=table + 2).reshape(count, 4)
        out = []
        for i in range(count):
            controls = points[(i + np.arange(4)) % count]
            a, b = controls[:2, 3]
            timer = 0
            while timer < 10000:
                t = timer / 10000.0
                weights = np.array(((1 - t)**3, 3*t**3 - 6*t*t + 4, -3*t**3 + 3*t*t + 3*t + 1, t**3)) / 6
                out.append(weights @ controls[:, :3])
                timer += max(1, int(10000 / (a + (b - a) * t)))
        return np.array(out)

    def add_anim_patrol(self, key, points, *, damage=0, radius=0, size=1, start=0):
        """Send a sampled racing-object path to the shared mover clock."""
        ticks = [self.world(pos) for pos in points for _ in range(2)]
        track = mkds_motion.Track(ticks, start=start * 2, step=2)
        flags = mkds_movers.FACE_PATH
        self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), damage, flags=flags),
                            'pos': ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.full(3, size),
                            'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': [track],
                            'hit': self.world((radius,) * 3)})

    def add_seagulls(self):
        """Import the beach's ten birds, each following one of the four ROM splines."""
        key = ('koopa_seagull', False, None)
        self.mover_models[key] = self.animated_actor_model(0x169b0, 0x16b60, 0.2)
        table = self.object_table('0016003200aa01f400280032008200c80028')
        routes = [self.object_spline(table + offset) for offset in (0x0, 0xbc, 0x180, 0x24c)]
        rng = random.Random(64)
        for index in range(10):
            centre = (-985, 15, 1200) if index < 5 else (328, 20, 2541)
            origin = np.array(centre) + (rng.randrange(-100, 100), rng.randrange(20), rng.randrange(-100, 100))
            self.add_anim_patrol(key, origin + routes[index % len(routes)])

    def add_penguins(self):
        """Import Sherbet Land's large penguin and the two groups of smaller penguins."""
        idle, walking = ('penguin_idle', False, None), ('penguin_walk', False, None)
        self.mover_models[idle] = self.animated_actor_model(0x8eb0, 0x9ac8, 0.2)
        self.mover_models[walking] = self.animated_actor_model(0x8eb0, 0x9ac8, 0.2, 1)
        table = self.object_table('0018ffec000000000050fff20000fff20050')
        self.add_anim_patrol(idle, self.object_spline(table) + (-383, 2, -690),
                             damage=mkds_movers.SPIN_DAMAGE, radius=12)
        for x, z, radius, turn in ((-2960, 1521, 100, 0x150), (-2490, 1612, 80, 0x100),
                                   (-2098, 1624, 80, -0x100), (-2080, 1171, 80, 0x150)):
            count = round(65536 / abs(turn))
            angles = np.linspace(0, math.copysign(2 * math.pi, turn), count, endpoint=False)
            route = np.column_stack((x + radius * np.sin(angles), np.full(count, -80), z + radius * np.cos(angles)))
            for start in (0, count // 2):
                self.add_anim_patrol(idle, route, damage=mkds_movers.SPIN_DAMAGE, radius=4, size=0.4, start=start)
        for x, z, heading, speed in ((146, -380, 0x9000, 1.0), (380, -766, 0x5000, 1.5),
                                      (-2300, -210, 0xc000, 2.5), (-2500, -250, 0x4000, 2.5),
                                      (-535, 875, 0x8000, 2.5), (-250, 953, 0x9000, 2.5)):
            direction = rotate_y((0.0, 0.0, 1.0), heading * (360 / 65536))
            speeds = np.concatenate((np.linspace(0.4, 0.8, 15), np.linspace(0.8, speed, 12),
                                     np.full(30, speed), np.linspace(speed, 0.4, 10)))
            distances = np.concatenate(([0.0], np.cumsum(speeds)))
            out = np.array((x, 0, z)) + distances[:, None] * direction
            course_route = np.concatenate((out, out[-2:0:-1]))
            self.add_anim_patrol(walking, course_route, damage=mkds_movers.SPIN_DAMAGE, radius=4, size=0.2)

    def add_valley_flags(self):
        """Bake the flag's five animated cloth joints into shared mover vertex frames."""
        key = ('valley_flag', False, None)
        address = [0x060142c0, 0x060143c8, 0x060144a8, 0x06014500, 0x06014558, 0x060145d0]
        scale = 0.027
        seg6 = self.data.seg[mk64.SEG6]
        frames = 29
        mats, triangles = [], []
        rsp = lit_rsp()
        joint_origin = np.repeat([self.world((0, 2040 * scale, 0))], frames, axis=0)
        joint_turn = np.zeros(frames)
        for part, dl in enumerate(address):
            part_mats, part_triangles = self.actor_model([dl], scale, rsp)
            if part:
                limb = 0x14714 + (part + 3) * 12
                frame_count, first = struct.unpack_from('>HH', seg6, limb + 8)
                if frame_count != frames:
                    raise ValueError(f'Yoshi Valley flag joint has {frame_count} frames, expected {frames}')
                joint_turn -= np.array(struct.unpack_from(f'>{frames}h', seg6, 0x145e8 + first * 2)) * (360.0 / 65536)
            for material, tri in part_triangles:
                vertices = []
                for p, uv, colour, _ in tri:
                    x, y, z = p
                    if part:
                        animated = np.array([o + rotate_y((x, -z, y), turn) for o, turn in zip(joint_origin, joint_turn)])
                    else:
                        animated = np.repeat([(-y, x, z)], frames, axis=0)
                    vertices.append((animated[0], uv, colour, None, animated[::2]))
                triangles.append((material + len(mats), vertices))
            mats.extend(part_mats)
            if part and part < len(address) - 1:
                length = (460, 460, 344, 288)[part - 1] * scale * self.scale
                joint_origin += [rotate_y((length, 0, 0), turn) for turn in joint_turn]
        self.mover_models[key] = mats, triangles
        spawns = self.object_table(VALLEY_FLAG_SPAWNS)
        for index in range(4):
            x, y, z, yaw = struct.unpack_from('>3hH', self.data.rom, spawns + index * 8)
            self.movers.append({
                'key': key, 'spec': mkds_movers.Mover('valley_flag', (mkds_movers.STILL,), 0),
                'pos': self.world((x, y, z)), 'rot': (0.0, yaw * (360 / 65536), 0.0),
                'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None,
                'on_ground': True,
            })

    def animated_actor_model(self, armature, animation_list, scale, clip=0):
        """Read an MK64 armature's display-list stack and bake its joint motion."""
        seg6 = self.data.seg[mk64.SEG6]
        animation = n64.u32(seg6, animation_list + clip * 4) & 0xffffff
        frames, joints, angles, channels = struct.unpack_from('>HHII', seg6, animation + 8)
        angles &= 0xffffff
        channels &= 0xffffff
        ticks = np.arange(frames + (frames % 2 == 0))[::2] % frames

        def channels_at(joint):
            values = []
            for axis in range(3):
                count, first = struct.unpack_from('>HH', seg6, channels + joint * 12 + axis * 4)
                samples = np.frombuffer(seg6, dtype='>i2', count=count, offset=angles + 2 * first)
                values.append(samples[np.where(ticks < count, ticks, 0)])
            return np.array(values, float)

        mats, triangles = [], []
        rsp = lit_rsp()
        stack = [np.broadcast_to(np.eye(4), (len(ticks), 4, 4))]
        joint, keep = 1, False
        while True:
            command, words = struct.unpack_from('>II', seg6, armature)
            current, armature = armature, armature + words * 4
            if command == 3:
                break
            if command == 1:
                keep = True
                continue
            if command == 2:
                stack.pop()
                continue
            if command != 0 or words != 7 or joint > joints:
                raise ValueError(f'Invalid MK64 armature command {command} at {current:#x}, joint {joint}')
            if not keep:
                stack.pop()
            keep = False
            model, x, y, z = struct.unpack_from('>I3i', seg6, current + 12)
            translation = np.array([[x], [y], [z]], float)
            if joint == 1:
                translation = translation + channels_at(0)
            turn = channels_at(joint) * (2 * math.pi / 65536)
            sx, sy, sz = np.sin(turn)
            cx, cy, cz = np.cos(turn)
            local = np.repeat([np.eye(4)], len(ticks), axis=0)
            local[:, :3, :3] = np.array([
                [cy * cz, cy * sz, -sy],
                [sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy],
                [cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy],
            ]).transpose(2, 0, 1)
            local[:, 3, :3] = translation.T * (scale * self.scale)
            stack.append(local @ stack[-1])
            joint += 1
            if not model:
                continue
            part_mats, part = self.actor_model([model], scale, rsp)
            for material, tri in part:
                vertices = []
                for p, uv, colour, _ in tri:
                    poses = (np.array([*p, 1.0]) @ stack[-1])[:, :3]
                    vertices.append((poses[0], uv, colour, None, poses))
                triangles.append((material + len(mats), vertices))
            mats.extend(part_mats)
        return mats, triangles

    def add_chain_chomps(self):
        """Import the two articulated jaws and patrol Rainbow Road against race traffic."""
        key = ('rainbow_chomp', False, None)
        self.mover_models[key] = self.animated_actor_model(0x16110, 0x1610c, 0.03)

        path = np.array(self.path_points(self.spec.path), float)
        # At a four-unit step, a full side-to-side swing takes about 427 source units.
        # Fit whole swings around the loop so the route joins without a lateral jump.
        distance = np.linalg.norm(np.roll(path, -1, axis=0) - path, axis=1)
        length = sum(distance)
        cycles = round(length / (4 * 4 * 0.8 / 0.03))
        along = np.concatenate(([0.0], np.cumsum(distance[:-1])))
        tangent = np.roll(path, -1, axis=0) - np.roll(path, 1, axis=0)
        side = np.column_stack((-tangent[:, 2], np.zeros(len(path)), tangent[:, 0]))
        side /= np.maximum(1e-9, np.linalg.norm(side, axis=1))[:, None]
        for index in (500, 800, 1100):
            phase = (along - along[index]) * cycles / length
            sway = 2 / math.pi * np.arcsin(np.sin(phase * 2 * math.pi))
            route = Lane([self.world(p) for p in (path + side * (48 * sway[:, None]) - (0, 15, 0))[::-1]], True)
            self.movers.append({'key': key, 'spec': mkds_movers.Mover('rainbow_chomp', (mkds_movers.PATH, mkds_movers.LOOP),
                                mkds_movers.BLAST, flags=mkds_movers.FACE_PATH),
                                'pos': route.points[len(path) - 1 - index], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': route, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'on_ground': True,
                                'world_speed': 4 * VEHICLE_UPDATES * self.scale, 'hit': self.world((30, 22, 30))})

    def add_neon_signs(self):
        """Import Rainbow Road's ten indexed images and their static or cycling palettes."""
        prefix = struct.pack('>6f', 1443, 1044, -5478, 1678, 1012, -4840)
        table = self.object_table(prefix.hex())
        spawns = [(-1431, 827, -2957), (799, 1193, -5891), (-2013, 555, 0)]
        spawns.extend(struct.unpack_from('>3f', self.data.rom, table + i * 12) for i in range(7))
        for i, spawn in enumerate(spawns):
            name = f'rainbow_neon_{i}'
            palette = 0x5400 + (i * 5 if i < 3 else i + 12) * 512
            images = [self.ci8_sprite(palette + j * 512, 0x8000 + i * 4096) for j in range(5 if i < 3 else 1)]
            key = self.add_actor_sprite(name, images, 256 * self.scale, 256 * self.scale)
            if i < 3:
                pattern, _ = self.mover_patterns[key]
                hold = 5 if i == 2 else 12
                sequence = [frame for frame in (0, 1, 2, 3, 4, 3, 2, 1) for _ in range(hold)]
                self.mover_patterns[key] = pattern, sequence
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(name, (mkds_movers.STILL,), 0),
                                'pos': self.world(spawn), 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'on_ground': True,
                                'distant_billboard': True})

    def add_boardwalk_bats(self):
        """Import Banshee Boardwalk's trash bin and the bat swarms at the two triggers."""
        key = ('boardwalk_trash_bin', False, None)
        self.mover_models[key] = self.actor_model([0x0600a9d8], 1.0, lit_rsp())
        bin_pos = self.world((-1765, 45, 70))
        roll = [0] * 720
        for tick in range(210):
            phase = tick % 16
            roll[2 * tick + 2:2 * tick + 4] = [-64 * min(phase, 16 - phase)] * 2
        bin_track = mkds_motion.Track([bin_pos] * len(roll), gates=[(0, 1150 * self.scale, 0, bin_pos)], step=2, roll=roll)
        self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), 0),
                            'pos': bin_pos, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                            'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': [bin_track]})

        images = [self.ci8_sprite(0x7bb8, 0x7db8 + frame * 2048, 32, 64) for frame in range(4)]
        key = self.add_actor_sprite('boardwalk_bat', images, 3.2 * self.scale, 3.2 * self.scale, mirror_s=True)
        rng = random.Random(64)
        for near, radius, count, release, origin, target_x, target_z, limit, rise in (
            (bin_pos, 1150, 40, 4, (-1775, 25, 130), -2500, (70, 220), -2540, True),
            (self.world((-1371, 31, -217)), 700, 30, 2, (-1371, 15, -232), -2100, (-290, -90), -2150, False),
        ):
            tracks = []
            for i in range(count):
                pos = np.array(origin, float) + (-rng.randrange(30), rng.randrange(25), rng.randrange(30))
                dx, dz = target_x - pos[0], rng.randrange(*target_z) - pos[2]
                yaw = math.atan2(dz, dx)
                speed = rng.randrange(5, 9)
                flight = []
                pitch = -0x2400
                while pos[0] > limit:
                    flight.append(self.world(pos))
                    if rise:
                        goal = 0x800 if len(flight) < 30 else 0
                        pitch += max(-0x400, min(0x400, goal - pitch))
                        angle = pitch * (2 * math.pi / 65536)
                    else:
                        angle = 0.0
                    pos += speed * np.array((math.cos(yaw) * math.cos(angle), -math.sin(angle),
                                             math.sin(yaw) * math.cos(angle)))
                # The source emits several bats per update and rearms after six seconds.
                # There are two converter keys per source update to keep the flight smooth.
                wait = 2 * (i // release + 2)
                ticks = [None] * wait + [p for p in flight for _ in range(2)]
                ticks += [None] * (720 - len(ticks))
                pattern = [((tick - wait) // 2) % len(images) for tick in range(len(ticks))]
                tracks.append(mkds_motion.Track(ticks, gates=[(0, radius * self.scale, 0, near)], step=2,
                                                hit=3 * self.scale, pattern=pattern))
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), mkds_movers.SPIN_DAMAGE),
                                'pos': near, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': tracks})

    def add_boardwalk_fish(self):
        """Bake the Cheep Cheep's ballistic jump and pitch from its vertical velocity."""
        key = ('boardwalk_fish', False, None)
        mats, triangles = self.actor_model([0x06007ba8], 2.0, lit_rsp())
        yaw = 0x5800 * (360 / 65536)
        horizontal = rotate_y((0.0, 0.0, 25.0), yaw)
        origin = np.array((-1650, -200, -1650), float)
        pos = origin.copy()
        flight, pitch = [self.world(pos)], [math.atan2(18, abs(horizontal[2]))]
        speed_y = 18.0
        for _ in range(70):
            speed_y -= 0.7
            pos += horizontal + (0.0, speed_y, 0.0)
            flight.append(self.world(pos))
            pitch.append(math.atan2(speed_y, abs(horizontal[2])))
        sin, cos = np.sin(pitch), np.cos(pitch)
        animated = []
        for material, tri in triangles:
            vertices = []
            for (x, y, z), uv, colour, _ in tri:
                poses = np.array([rotate_y((x, yp, zp), yaw) for yp, zp in zip(y * cos + z * sin, z * cos - y * sin)])
                vertices.append((poses[0], uv, colour, None, poses))
            animated.append((material, vertices))
        self.mover_models[key] = mats, animated
        path = self.path_points(self.spec.path)
        trigger = self.world(path[165])
        ticks = [None] * 2 + [p for p in flight for _ in range(2)] + [None] * 6
        poses = [0.0] * 2 + [2 * i / (2 * len(flight) - 1) for i in range(len(flight)) for _ in range(2)] + [0.0] * 6
        track = mkds_motion.Track(ticks, gates=[(0, 105 * self.scale, 0, trigger)], step=2, hit=0, anim=poses)
        self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), 0),
                            'pos': flight[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                            'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': [track]})

    def add_boardwalk_ghosts(self):
        """Import the shared Boo sheet and place two groups along the original course route."""
        width, height, count = 48, 40, 29
        frame_size = width * height
        block = self.object_table((b'MIO0' + struct.pack('>I', frame_size * count)).hex())
        sheet = n64.mio0(self.data.rom, block)
        palette = mk64.rgba16(self.data.seg[mk64.SEG6][0x5c80:0x5e80])
        for index, frame in enumerate((0, 14)):
            first = frame * frame_size
            image = mk64.decode_texture(sheet[first:first + frame_size], mk64.FMT_CI, 1, width, height, palette)
            key = self.add_actor_sprite(f'boardwalk_boo_{index}', [image], 3.6 * self.scale, 3.0 * self.scale)
            self.mover_models[('boardwalk_boo', False, index)] = self.mover_models.pop(key)
        key = ('boardwalk_boo', False, 0)
        path = self.path_points(self.spec.path)
        for first, last in ((0xc9, 0x119), (0x1ff, 0x26d)):
            route = np.array(path[first:last], float)
            anchor = (route.min(0) + route.max(0)) / 2
            radius = np.linalg.norm(route - anchor, axis=1).max()
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.GHOST,), 0),
                                'pos': self.world(anchor), 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [radius * self.scale] + [0] * 7, 'over': 0.0,
                                'id': None, 'ghost_count': 5})

    def add_thwomps(self):
        """Import the castle's full hazard roster, including the two upper-floor patrols."""
        key = ('castle_thwomp', False, None)
        materials, triangles = self.actor_model([0x06009088], 1.0, lit_rsp())
        face = materials[triangles[0][0]]
        names = [f'castle_thwomp_face_{frame}' for frame in range(6)]
        for frame, name in enumerate(names):
            self.textures.images[name] = self.ci8_sprite(0x6f38, 0x7138 + frame * 1024, 16, 64)
        face.tex, face.width, face.height = names[0], 16, 64
        # The renderer loads one half of the face with mirrored S wrapping.
        face.teximage = (1 << 16) | (1 << 18)
        self.mover_models[key] = materials, triangles
        self.mover_patterns[key] = FramePattern({face.name: names}), None

        # Engine classes share the opening positions. Include the final two rows to select 150cc.
        signature = '0320f92a00010000044cf92a0001000102bcf95c0002000004b0f8f800020001'
        signature += '04b0f5ba0003000004b0f59200030001091af5c900040000091af5ab00040001'
        signature += '091af58d000400020596f92f00060000082af9f200050000073af9f200050001'
        table = self.object_table(signature)
        for i in range(12):
            x, z, group, phase = struct.unpack_from('>4h', self.data.rom, table + i * 8)
            size = 1.5 if group == 6 else 1.0
            yaw = 90.0 if group in (3, 5) else -90.0
            gate = ()
            if group == 6:
                poses = [(x, 10, z)] * 360
                faces = [3 + i // 6 % 3 if i < 108 else 0 for i in range(len(poses))]
                gate = [(0, 100 * self.scale, 0, self.world(poses[0]))]
            elif group in (1, 4):
                peak = 45
                lower = np.maximum(0.0, peak - np.arange(1, math.ceil(peak / 2) + 1) * 2.0)
                upper = np.minimum(peak, np.arange(1, peak * 2 + 1) * 0.5)
                heights = [peak] * 60 + list(lower) + [0.0] * 9 + list(upper)
                poses = [(x, y, z) for y in heights]
                faces = [0 if y >= 16 else 1 if y >= 8 else 2 for y in heights]
                if group == 1:
                    gate = [(0, 300 * self.scale, 0, self.world(poses[0]))]
            else:
                if group == 5:
                    axis, reach, speed, y = 2, -250, (1.0, 1.5)[phase], 70
                elif group == 3:
                    axis, reach, speed, y = 0, 100 if phase == 0 else -100, 5.0, 15
                    gate = [(0, 300 * self.scale, 0, self.world((x, y, z)))]
                else:
                    axis, reach, speed, y = 0, 200 if phase == 0 else -200, 4.0, 20
                line = np.linspace(0.0, reach, math.ceil(abs(reach) / speed) + 1)
                offsets = np.concatenate((line, line[-2:0:-1]))
                poses = np.repeat([[x, y, z]], len(offsets), axis=0).astype(float)
                poses[:, axis] += offsets
                faces = [i // 12 % 3 for i in range(len(poses))]
            ticks = [self.world(p) for p in poses for _ in range(2)]
            pattern = [f for f in faces for _ in range(2)]
            start = phase * 120 % len(ticks) if group == 4 else 0
            damage = mkds_movers.SQUISH if group in (1, 4) else 0
            track = mkds_motion.Track(ticks, start=start, gates=gate, step=2, pattern=pattern,
                                      drop_key=self.scale if damage else None)
            flags = mkds_movers.SOLID | (mkds_movers.DROPS if damage else 0)
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), damage, flags=flags),
                                'pos': ticks[0], 'rot': (0.0, yaw, 0.0), 'size': np.full(3, size),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': [track]})

    def smoke_pixels(self):
        """The four common I8 particle tiles."""
        data = self.data.seg[mk64.SEG13]
        return np.frombuffer(data, dtype=np.uint8, count=4 * 1024, offset=0x2bc58).reshape(4, 32, 32)

    def flame_frames(self):
        """Apply the source's orange flame tint to the common puffs."""
        images = []
        for frame in self.smoke_pixels():
            amount = frame.astype(float) / 255
            rgb = np.stack((100 + amount * 155, 20 + amount * 210, amount * 70), axis=2)
            images.append(np.dstack((rgb, (frame > 100) * 255)).astype(np.uint8))
        return images

    def add_vehicle_exhaust(self, parent, mounts, interval, life):
        """Emit a rising trail at each local chimney as a vehicle follows its path."""
        name = 'vehicle_exhaust'
        key = (name, False, None)
        if key not in self.mover_models:
            raw = self.data.seg[mk64.SEG13][0x29458:0x29858]
            image = mk64.decode_texture(raw, mk64.FMT_I, 1, 32, 32)
            key = self.add_actor_sprite(name, [image], 16 * self.scale, 16 * self.scale)
        spec = mkds_movers.Mover(name, (mkds_movers.EXHAUST, interval, life), 0)
        for xyz in mounts:
            self.movers.append({'key': key, 'spec': spec, 'pos': parent['pos'], 'rot': (0.0, 0.0, 0.0),
                                'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None,
                                'parent': parent, 'exhaust_offset': self.world(xyz), 'source_scale': self.scale})

    def add_start_balloons(self):
        """Import and tint the two original HUD balloon halves for the race staging area."""
        origins = {'mario_raceway': ((0, 5, -240), 200, 150),
                   'royal_raceway': ((-64, 5, -330), 360, 180),
                   'luigi_raceway': ((-140, -44, -215), 300, 150)}
        origin, width, depth = origins[self.name]
        rom = self.data.rom
        colours = self.object_table('c801000070011079510059707055007a7e00')
        palette = mk64.rgba16(rom[colours - 0x1c60:colours - 0x1a60])
        parts = []
        for signature in ('4d494f30000008000000003c000001b4', '4d494f30000008000000002c00000146'):
            pixels = n64.mio0(rom, self.object_table(signature))
            parts.append(mk64.decode_texture(pixels, mk64.FMT_CI, 1, 64, 32, palette))
        balloon = np.concatenate(parts, axis=0)
        tracks = [[] for _ in range(8)]
        rng = random.Random(64)
        for _ in range(100):
            across = rng.randrange(width)
            y = rng.randrange(30)
            z = rng.randrange(depth)
            pos = np.array(origin) + (width / 2 - across, y, 200 - z)
            speed = 0.8 + 0.25 * (across % 4)
            motion = [self.world(pos + (0, speed * age, 0)) for age in range(math.ceil(60 / speed) + 28)]
            ticks = [p for p in motion for _ in range(2)] + [None] * 8
            tracks[across % 8].append(mkds_motion.Track(ticks, gates=[(len(ticks) - 2, 0, mkds_motion.LAP_ONCE, None)],
                                                     step=2, hit=0))
        for i, group in enumerate(tracks):
            if not group:
                continue
            tint = np.frombuffer(rom[colours + 3 * i:colours + 3 * i + 3], np.uint8).astype(float) / 255
            image = balloon.copy()
            image[:, :, :3] = (255 * (image[:, :, :3] / 255) * tint).astype(np.uint8)
            key = self.add_actor_sprite(f'start_balloon_{i}', [image], 4.8 * self.scale, 4.8 * self.scale)
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.KEYS, None), 0),
                                'pos': group[0].ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': group})

    def add_sky_sprites(self):
        """Pack the ROM's horizon-relative cloud and star sheets for the viewport renderer."""
        clouds = {
            'luigi_raceway': ('04fafff6009600004718003c007d0000', '4d494f3000000c000000007c000002bc'),
            'moo_moo_farm': ('00b60050004100004718003c00640000', '4d494f3000000c000000007400000274'),
            'yoshi_valley': ('00b60050004100004718003c00640000', '4d494f3000000c000000007400000274'),
            'koopa_troopa_beach': ('1554001e00c80000ce2c001e00c80000', '4d494f30000010000000005c0000029e'),
            'royal_raceway': ('60b0003c007d0000b8d8003700640000d548000a00820000', '4d494f30000010000000006000000298'),
            'sherbet_land': ('4718003c007d00005550004600960000954c002d004b0000f5460028004b0000',
                             '4d494f3000000c000000007800000236'),
            'kalimari_desert': ('1ffe0028004b000060b0003c007d0000', '4d494f300000100000000068000002aa'),
            'mario_raceway': ('1ffe0028004b000060b0003c007d0000', '4d494f300000100000000068000002aa'),
        }
        stars = {
            'toads_turnpike': '02220032000a000004fa0046000f0000',
            'rainbow_road': '02220032000a000004fa0046000f0000',
            'wario_stadium': '02220050000a000004fa0064000f0000',
        }
        if self.name in clouds:
            signature, texture = clouds[self.name]
            pixels = n64.mio0(self.data.rom, self.object_table(texture))
            width, height, twinkle = 64, 32, 0
        elif self.name in stars:
            signature = stars[self.name]
            pixels = self.data.seg[mk64.SEG13][0x293d8:0x29458]
            width, height, twinkle = 16, 16, 1
        elif self.name == 'frappe_snowland':
            self.add_falling_snow()
            return
        else:
            return
        groups = {}
        table = self.object_table(signature)
        for yaw, height_above, size, group in struct.iter_unpack('>4h', self.data.rom[table:table + 8 * 100]):
            if yaw == -1:
                break
            groups.setdefault(group, []).append((yaw, height_above, size))
        else:
            raise ValueError(f'{self.name}: sky sprite table is missing its terminator')
        size = width * height // 2
        for group, places in groups.items():
            image = mk64.decode_texture(pixels[group * size:(group + 1) * size], mk64.FMT_I, 0, width, height)
            name = f'sky_star_{group}' if twinkle else f'sky_cloud_{group}'
            key = self.add_actor_sprite(name, [image], 4, 4)
            spec = mkds_movers.Mover(name, (mkds_movers.SKY_SPRITES, width, height, twinkle), 0)
            self.movers.append({'key': key, 'spec': spec, 'pos': self.start[0], 'rot': (0.0, 0.0, 0.0),
                                'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0,
                                'id': None, 'sky_sprites': places})

    def add_falling_snow(self):
        """Falling snow uses the same source sprite as the stars, drawn in front of the sky."""
        pixels = self.data.seg[mk64.SEG13][0x293d8:0x29458]
        image = mk64.decode_texture(pixels, mk64.FMT_I, 0, 16, 16)
        key = self.add_actor_sprite('falling_snow', [image], 4, 4)
        spec = mkds_movers.Mover(key[0], (mkds_movers.SKY_SPRITES, 16, 16, 2), 0)
        self.movers.append({'key': key, 'spec': spec, 'pos': self.start[0], 'rot': (0.0, 0.0, 0.0),
                            'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'over': 0.0,
                            'id': None, 'sky_sprites': []})

    def add_torch_particles(self):
        """Place the Jungle Parkway's eight continuously flickering torch sprites."""
        key = self.add_actor_sprite('jungle_torch', self.flame_frames(), 12.8 * self.scale, 12.8 * self.scale)
        pattern, _ = self.mover_patterns[key]
        self.mover_patterns[key] = pattern, [0, 0, 1, 1, 2, 2, 3, 3]
        table = self.object_table('fda6ffa00068fd1fffa10136fcb0ffa6021d')
        for i in range(8):
            position = self.world(struct.unpack_from('>3h', self.data.rom, table + i * 6))
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.STILL,), 0),
                                'pos': position, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'on_ground': True})

    def add_kiwano_fruit(self):
        """Import the three fruit frames for the runtime's grass-triggered projectile."""
        first = self.object_table('4d494f300000040000000064000000c2')
        rom = self.data.rom
        palette = mk64.rgba16(self.data.seg[mk64.SEG6][0x13978:0x13b78])
        frames = [mk64.decode_texture(n64.mio0(rom, first + offset), mk64.FMT_CI, 1, 32, 32, palette)
                  for offset in (0, 0x330, 0x69c)]
        key = self.add_actor_sprite('kiwano_fruit', frames, 2 * self.scale, 2 * self.scale)
        route = Lane([self.world(point) for point in self.path_points(self.spec.path)], True)
        spec = mkds_movers.Mover(key[0], (mkds_movers.GRASS_PROJECTILE,), mkds_movers.SPIN_DAMAGE, count=4)
        self.movers.append({'key': key, 'spec': spec,
                            'pos': route.points[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                            'path': route, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'source_scale': self.scale})

    def add_statue_flames(self):
        """Import the five statue emitters using the smoke sheet the source tints orange."""
        images = self.flame_frames()
        table = self.object_table('08890075f90a08890075f9d007c10075f90a07c10075f9d0')
        emitters = [((-68, 80, -1840), 0x2100, 750, 20, 8.0, 14, 1.0, 4.0)]
        for index in range(4):
            at = struct.unpack_from('>3h', self.data.rom, table + index * 6)
            emitters.append((at, (index % 2) * 0x8000, 300, 10, 4.0, 2, 0.5, 1.0))
        for (origin, yaw, near, count, speed, tilt_ticks, first, largest) in emitters:
            name = 'statue_flame_large' if count == 20 else 'statue_flame_small'
            duration = tilt_ticks + 10
            key = (name, False, None)
            if key not in self.mover_models:
                key = self.add_actor_sprite(name, images, 16 * self.scale, 16 * self.scale)
                materials, triangles = self.mover_models[key]
                growth = np.minimum(largest, first + 0.1 * np.arange(0, 2 * duration + 1, 2))
                self.mover_models[key] = materials, [
                    (mi, [(np.array(p) * first, uv, colour, normal, growth[:, None] * p)
                          for p, uv, colour, normal in tri]) for mi, tri in triangles
                ]
            at = self.world(origin)
            angles = [max(0, 0xc00 - 0x400 * max(0, i - tilt_ticks)) * 2 * math.pi / 65536 for i in range(duration)]
            offsets = [(0.0, -speed * math.sin(pitch), speed * math.cos(pitch)) for pitch in angles]
            delta = np.cumsum([rotate_y(p, yaw * (360 / 65536)) for p in offsets], axis=0)
            flight = [self.world(origin + p) for p in delta]
            tracks = []
            for index in range(count):
                ticks, anim, pattern = [None] * 480, [0.0] * 480, [0] * 480
                for fire in (0, 90, 180):
                    for age, pos in enumerate(flight):
                        start = fire + index * 2 + age + 2
                        ticks[start] = pos
                        anim[start] = 2 * age / (2 * duration + 1)
                        pattern[start] = (age + index) % len(images)
                tracks.append(mkds_motion.Track([p for p in ticks for _ in range(2)], gates=[(0, near * self.scale, 0, at)],
                                                step=2, hit=0, anim=[a for a in anim for _ in range(2)],
                                                pattern=[p for p in pattern for _ in range(2)]))
            self.movers.append({'key': key, 'spec': mkds_movers.Mover(name, (mkds_movers.KEYS, None), 0),
                                'pos': at, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3),
                                'path': None, 'settings': [0] * 8, 'over': 0.0, 'id': None, 'tracks': tracks})

    def add_balloon(self):
        """Import the balloon and move its crate on the same keys, ten source units below."""
        key = ('luigi_balloon', False, None)
        mats, triangles = self.actor_model([0x0600f960, 0x0600f650], 1, lit_rsp())
        self.mover_models[key] = mats, triangles
        # init_hot_air_balloon descends once. The later rise, hover and descent repeat.
        height = 300.0
        heights = [height]
        while height > 18:
            height -= 2
            heights.append(height)
        for tick in range(1, 41):
            height += -2 + 0.05 * tick
            heights.append(height)
        heights.extend([height] * (-len(heights) % 3))
        restart = len(heights)
        bottom = height
        rise = [0.05 * tick for tick in range(1, 21)] + [1.0] * 90 + [1.0 - 0.05 * tick for tick in range(1, 21)]
        for velocity in rise + [-v for v in rise]:
            height += velocity
            heights.append(height)
        heights.extend([bottom] * 91)
        heights.extend([bottom] * ((1 - len(heights)) % 3))  # retain the last sample on the key grid
        placement = {'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None,
                     'settings': [0] * 8, 'over': 0.0, 'id': None}
        for model, lift, damage in ((key, 0.0, 0), (None, -10.0, mkds_movers.ITEM_BOX)):
            ticks = [self.world((-176, y + lift, -2323)) for y in heights]
            motion = mkds_motion.Track(ticks, restart=restart, yaw_rate=16 * mkds_movers.TICKS if model else 0)
            self.movers.append({
                **placement, 'key': model,
                'spec': mkds_movers.Mover(model[0] if model else None, (mkds_movers.KEYS, None), damage),
                'pos': ticks[0], 'tracks': [motion], 'crate_centered': model is None,
            })

    def add_moles(self):
        """Moo Moo Farm's moles (MOLE_HOLES): a keyed picture at each hole, its frames a texture pattern."""
        seg6 = self.data.seg[mk64.SEG6]
        palette = mk64.rgba16(bytes(seg6[MOLE_TLUT:MOLE_TLUT + 512]))
        frames = []
        for f in range(MOLE_FRAME_COUNT):
            at = MOLE_FRAMES + 0x800 * f
            frames.append(mk64.decode_texture(bytes(seg6[at:at + 0x800]), mk64.FMT_CI, 1, 32, 64, palette))
        h = MOLE_QUAD * MOLE_SCALE * self.scale
        key = self.add_actor_sprite('mole', frames, h, h, mirror_s=True)
        dust_image = mk64.decode_texture(seg6[0x13670:0x13870], mk64.FMT_RGBA, 2, 16, 16)
        dirt_key = self.add_actor_sprite('mole_dirt', [dust_image], 1.2 * self.scale, 1.2 * self.scale)
        # a pop, a tick at a time: how far over its origin, and its frame
        pop, offset = [], 0.0
        while offset < MOLE_TOP:
            offset = min(offset + MOLE_RISE, MOLE_TOP)
            pop.append((offset, 0))
        pop += [(offset, 0)] * MOLE_STAY
        while offset > MOLE_LOW:
            offset = max(offset - MOLE_SINK, MOLE_LOW)
            pop.append((offset, 0))
        leap = len(pop)
        speed, tick = MOLE_LEAP, 0
        while True:
            speed -= MOLE_FALL
            offset += speed
            if offset <= 0:
                break
            pop.append((offset, min(1 + tick // MOLE_FRAME_TICKS, MOLE_FRAME_COUNT - 1)))
            tick += 1
        rng = random.Random(64)
        size = MOLE_SIZE * self.scale
        for holes, out in zip(MOLE_HOLES, MOLES):
            cycle = (sum(MOLE_WAIT) / 2 + len(pop)) * len(holes) / out  # a mole leaves each hole free this long on average
            for hole in holes:
                origin = self.world(np.array(hole, float) - (0.0, MOLE_UNDER, 0.0))
                wait = max(MOLE_WAIT[0], int(round(rng.uniform(0.5, 1.5) * (cycle - len(pop)))))
                ticks = [None] * wait + [origin + (0.0, o * self.scale, 0.0) for o, _ in pop]
                frames = [0] * wait + [f for _, f in pop]
                track = mkds_motion.Track(ticks, gates=[(0, MOLE_NEAR * self.scale, 0, origin)], pattern=frames)
                self.movers.append({'key': key, 'spec': mkds_movers.Mover('mole', (mkds_movers.KEYS, None), mkds_movers.BLAST), 'pos': origin,
                                    'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8, 'tracks': [track],
                                    'over': 0.0, 'id': None, 'struck': mkds_movers.TOUCHED, 'hit': (size, size, size)})
                launch = (wait + leap) // track.step * mkds_movers.KEY_MS
                self.movers.append({'key': dirt_key, 'spec': mkds_movers.Mover(dirt_key[0], (mkds_movers.BURST_SPRITES,), 0),
                                    'pos': origin, 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None,
                                    'settings': [0] * 8, 'over': 0.0, 'id': None, 'launch': launch,
                                    'parent': self.movers[-1], 'source_scale': self.scale})

    def add_ferry(self):
        """D.K.'s Jungle Parkway's paddle boat, run update by update as update_vehicle_paddle_boats runs it, its places
        a tick apart handed to Mover.c as keys, a lap of the ferry path: it slows in the bends. A kart it touches is
        thrown, as MK64's tumbles."""
        path = self.vehicle_path(FERRY_PATH)
        count = len(path)
        pos, index, speed, heading = np.array(path[0], float), 0, FERRY_SPEED, 0.0
        places, passed = [], 0
        while True:
            was = index
            pos, index = follow_vehicle_path(path, pos, index, speed)
            passed += (index - was) % count
            if passed >= count:
                break
            look = path[(index + FERRY_LOOK) % count] - pos
            want = math.atan2(look[0], look[1]) * 0x8000 / math.pi
            turn = (want - heading + 0x8000) % 0x10000 - 0x8000
            if abs(turn) > FERRY_TURNING:
                top, rate, most = FERRY_SLOW
                speed = max(speed - rate, top) if speed > top else speed
            else:
                top, rate, most = FERRY_FAST
                speed = min(speed + rate, top) if speed < top else speed
            heading += max(-most, min(most, turn))
            places += [pos.copy()] * (mkds_movers.TICKS // VEHICLE_UPDATES)
        key = ('paddle_boat', False, None)
        self.mover_models[key] = self.actor_model(FERRY_LISTS, 1.0, lit_rsp())  # render_actor_paddle_boat sets G_LIGHTING
        self.mover_models[wheel_key(FERRY_WHEEL)] = self.actor_model([FERRY_WHEEL], 1.0, lit_rsp())
        ticks = [self.world((p[0], FERRY_Y, p[1])) for p in places]
        self.movers.append({'key': key, 'spec': mkds_movers.Mover('paddle_boat', (mkds_movers.KEYS, None), mkds_movers.BLAST, flags=mkds_movers.FACE_PATH),
                            'pos': ticks[0], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': None, 'settings': [0] * 8,
                            'over': 0.0, 'id': None, 'tracks': [mkds_motion.Track(ticks)], 'hit': self.world(FERRY_HALF),
                            'wheels': [(wheel_key(FERRY_WHEEL), self.world(FERRY_WHEEL_AT), turn_rate(FERRY_WHEEL_TURN))]})
        self.add_vehicle_exhaust(self.movers[-1], [(-30, 180, 45), (30, 180, 45)], 333, 1400)

    def add_traffic(self):
        """Toad's Turnpike's vehicles (TRAFFIC): each on its lane of the CPU path, on the ground under it, at its
        kind's speed; a kart one touches is thrown, as MK64's tumbles, and a kart with the mask drives through."""
        path = [np.array(p, float) for p in self.path_points(self.spec.path)]
        count = len(path)
        cells = self.ground_cells()

        def lane(kind):
            """A lane's points in world units: set_track_offset_position's share between the side paths, which
            calculate_track_boundaries puts MAX_SEPARATION either side of each point, square to the way to the next."""
            out = []
            for i in range(0, count, TRAFFIC_PATH_STEP):
                p, ahead = path[i], path[(i + 1) % count]
                way = (ahead - p)[[0, 2]]
                right = np.array([-way[1], 0.0, way[0]]) / max(float(np.hypot(*way)), 1e-9)
                share = LANES[i >= LANE_NARROWS][kind]
                at = self.world(p + right * share * MAX_SEPARATION)
                found = ground_under(at[0], at[2], at[1] + ROUTE_SEARCH, cells.get((int(at[0] // 256), int(at[2] // 256)), ()))
                if found is not None:
                    at[1] = found[0]
                out.append(at)
            return Lane(out, True)

        lanes = [lane(kind) for kind in range(3)]
        for name, address, scale, first, length, width in TRAFFIC:
            cargo = BOX_TRUCK_CARGO if name == 'box_truck' else (None,)
            for i in range(TRAFFIC_EACH):
                kind, load = i % 3, cargo[i % len(cargo)]
                key = (name if load is None else f'{name}{i % len(cargo)}', False, None)
                if key not in self.mover_models:
                    self.mover_models[key] = self.actor_model(([load] if load is not None else []) + [address], scale)
                speed = TRAFFIC_CC * 90 / 216 + (TRAFFIC_FAST if kind == 2 else TRAFFIC_SLOW)
                start = ((i * count) // TRAFFIC_EACH + first) % count
                route = lanes[kind]
                self.movers.append({'key': key, 'spec': mkds_movers.Mover(key[0], (mkds_movers.PATH, mkds_movers.LOOP), mkds_movers.BLAST, 0, mkds_movers.FACE_PATH),
                                    'pos': route.points[start // TRAFFIC_PATH_STEP], 'rot': (0.0, 0.0, 0.0), 'size': np.ones(3), 'path': route,
                                    'settings': [0] * 8, 'over': 0.0, 'id': None, 'on_ground': True,
                                    'world_speed': speed * VEHICLE_UPDATES * self.scale,
                                    'hit': self.world((width, TRAFFIC_HEIGHT, length))})

    # ---- collision (src/racing/collision.c: generate_collision_mesh, add_collision_triangle)
    def collision(self):
        out = []
        sources = [(a, s, 0) for a, s in self.spec.collide]
        at, count = self.spec.sections
        for i in range(count):
            a, surface, _, flags = struct.unpack_from('>IBBH', self.data.seg[mk64.SEG6], at + 8 * i)
            sources.append((a, surface, flags))
        triangles = []
        for address, surface, flags in sources:
            for vs, _ in self.data.run(address, skip=self.spec.skip):
                if not all(v[3] == NO_COLLISION_FLAG for v in vs):
                    vertex_flag = vs[0][3] if all(v[3] == vs[0][3] for v in vs) else 0
                    triangles.append(([v[0] for v in vs], surface, flags, vertex_flag))
        path_bottom = min(p[1] for p in self.path_points(self.spec.path))
        for corners, surface, flags, vertex_flag in triangles:
            p = [np.array(self.course_corners.get(c, c), float) for c in corners]
            n = np.cross(p[1] - p[0], p[2] - p[0])
            length = np.linalg.norm(n)
            if length == 0:
                continue
            n /= length
            if flags & FLOOR_FLAG and abs(n[1]) > 0.9:
                continue
            if flags & WALL_FLAG and abs(n[1]) < 0.1:
                continue
            # the game tests a triangle facing most along y as ground, the rest as walls
            floor = abs(n[1]) >= abs(n[0]) and abs(n[1]) >= abs(n[2])
            kind = SURFACES.get(surface, ROAD) if floor else WALL
            # MK64 throws a kart back from its off-course ground (0x400); a converted course
            # rescues it there instead, so the zone cannot be crossed as a shortcut
            if floor and vertex_flag in (RESCUE_VERTEX_FLAG, TUMBLE_VERTEX_FLAG):
                kind = FALL
            # A flat default-surface basin far below the driveable route is a
            # landing floor for the fall, not a place to resume driving.
            if surface == SURFACE_DEFAULT and n[1] > 0.99 and max(v[1] for v in p) < path_bottom - FALL_DEPTH:
                kind = FALL
            q = [self.world(x) for x in p]
            height = self.spec.fall
            # The dry exception is spatial. A default floor can overlap the
            # snow mesh exactly, so its rescue height comes from the cut-out plane.
            if floor and height is not None and self.spec.dry is None and kind != FALL and min(v[1] for v in p) < height:
                poly = [{'pos': v} for v in q]
                for above, terrain in ((True, kind), (False, FALL)):
                    for tri in fan(clip(poly, 'pos', 1, height * self.scale, above)):
                        if area(tri) > 1e-6:
                            attr = terrain << 8
                            out.append((*[v['pos'] for v in tri], n, attr))
                            self.surfaces.append(surface)
            else:
                attr = kind << 8
                out.append((q[0], q[1], q[2], n, attr))
                self.surfaces.append(surface)
        return self.drop_buried_walls(out)

    def drop_buried_walls(self, tris):
        """MK64 tests a wall against the kart's body, over the ground: a wall whose top is the floor in front of it
        (the skirt under Bowser's Castle's drawbridge) stops nothing there, where a CTR wall quad stops a kart dead."""
        floors = [t for t in tris if kcl_type(t[4]) != WALL]
        cells = {}
        for t in floors:
            xs, zs = [v[0] for v in t[:3]], [v[2] for v in t[:3]]
            for gx in range(int(min(xs) // 64), int(max(xs) // 64) + 1):
                for gz in range(int(min(zs) // 64), int(max(zs) // 64) + 1):
                    cells.setdefault((gx, gz), []).append(t)

        def find_floor(pos, top):
            return ground_under(pos[0], pos[2], top,
                                cells.get((int(pos[0] // 64), int(pos[2] // 64)), ()))

        keep, surfaces = [], []
        for t, surface in zip(tris, self.surfaces):
            if kcl_type(t[4]) == WALL and abs(t[3][1]) < 0.6:
                ordered = sorted(t[:3], key=lambda v: -v[1])
                v0, v1, v2 = ordered
                top, bottom = v0[1], v2[1]
                nh = np.array((t[3][0], 0.0, t[3][2]), float)
                nh_len = np.linalg.norm(nh)
                nh = nh / nh_len if nh_len > 1e-6 else t[3]
                if top - v1[1] <= max(0.5 * self.scale, (top - bottom) * 0.4):
                    samples = [v0 * (1 - s) + v1 * s for s in (0.25, 0.5, 0.75)]
                    anchor = (v0 + v1) / 2
                else:
                    centroid_top = np.array((sum(v[0] for v in t[:3]) / 3, top, sum(v[2] for v in t[:3]) / 3), float)
                    samples = [v0, centroid_top]
                    anchor = v0
                front = anchor + nh * BURIED_PROBE * self.scale
                tolerance = SEAM * self.scale
                found = find_floor(front, anchor[1] + tolerance)
                if found is not None and found[0] >= anchor[1] - tolerance:
                    continue
                back = anchor - nh * BURIED_PROBE * self.scale
                if top - bottom <= WALKABLE_STEP * self.scale:
                    # A shallow riser between two treads is a change of ground height.
                    # Require a full kart-width tread behind the top so thin fence or
                    # guardrail caps (such as D.K.'s Jungle Parkway's wooden fences) keep
                    # their wall collision.
                    middle = sum(t[:3]) / 3
                    offset = nh * BURIED_PROBE * self.scale
                    high = find_floor(middle - offset, top + tolerance)
                    far_high = find_floor(middle - nh * WALKABLE_TREAD * self.scale, top + tolerance)
                    low = find_floor(middle + offset, bottom + tolerance)
                    if (high is not None and high[0] >= top - tolerance and kcl_type(high[1][4]) != FALL
                            and far_high is not None and far_high[0] >= top - tolerance and kcl_type(far_high[1][4]) != FALL
                            and low is not None and low[0] >= bottom - tolerance and kcl_type(low[1][4]) != FALL):
                        continue
                if ramp_skirt(t, cells.get((int(back[0] // 64), int(back[2] // 64)), ()), self.scale):
                    continue
                # The reverse face of a drop wall catches the kart as it leaves
                # a road lip, whatever lies below: a valley, a rescue surface, or
                # lower road (Koopa Troopa Beach's jump crests, Bowser's Castle's
                # bridge lips). Probe along the upper edge so a sloped lip does
                # not miss the road at its lateral corner.
                for p in samples:
                    base = find_floor(p - nh * BURIED_PROBE * self.scale, p[1] + tolerance)
                    if base is not None and base[0] >= p[1] - 2 * tolerance and kcl_type(base[1][4]) != FALL:
                        t = (*t[:4], t[4] | ONE_SIDED_WALL)
                        break
            keep.append(t)
            surfaces.append(surface)
        self.surfaces = surfaces
        return keep

    def close_floor_slits(self):
        """Bridge a drivable edge that stops short of a wall's foot. MK64 cut its ground around a rock's whole
        footprint, and the rock's face leans out over the cut, so the ground ended a little before the face rose:
        a kart rolled into the slit under the lean and fell to the rescue plane (Koopa Troopa Beach's rocks). The
        edge reaches across, at its own height, until it meets the face."""
        reach = FLOOR_SLIT * self.scale
        lift = 2 * self.scale
        floors, walls = [], []
        for i, t in enumerate(self.kcl):
            kind = kcl_type(t[4])
            if kind == WALL:
                walls.append(t)
            elif kind != FALL and t[3][1] > 0.7:
                floors.append(i)
        cell = max(reach * 2, 64)

        def cells(points):
            points = np.asarray(points)
            for x in range(int(points[:, 0].min() // cell), int(points[:, 0].max() // cell) + 1):
                for z in range(int(points[:, 2].min() // cell), int(points[:, 2].max() // cell) + 1):
                    yield x, z
        wall_grid, floor_grid = defaultdict(list), defaultdict(list)
        for t in walls:
            for c in cells(t[:3]):
                wall_grid[c].append(t)
        for i in floors:
            for c in cells(self.kcl[i][:3]):
                floor_grid[c].append(self.kcl[i])

        def key(p):
            return tuple(np.round(p / (SEAM * self.scale)).astype(int))
        uses = defaultdict(list)
        for i in floors:
            t = self.kcl[i]
            for j in range(3):
                uses[frozenset((key(t[j]), key(t[(j + 1) % 3])))].append((i, j))

        def hit(origin, direction, tri):
            """Distance along a horizontal ray to a triangle, Moller-Trumbore."""
            a, b, c = tri[:3]
            e1, e2 = b - a, c - a
            h = np.cross(direction, e2)
            det = np.dot(e1, h)
            if abs(det) < 1e-9:
                return None
            s = origin - a
            u = np.dot(s, h) / det
            if u < 0 or u > 1:
                return None
            q = np.cross(s, e1)
            v = np.dot(direction, q) / det
            if v < 0 or u + v > 1:
                return None
            d = np.dot(e2, q) / det
            return d if d >= 0 else None

        added = []
        for edge, used in uses.items():
            if len(used) != 1:
                continue
            i, j = used[0]
            t = self.kcl[i]
            a, b = t[j], t[(j + 1) % 3]
            centre = sum(t[:3]) / 3
            along = b - a
            along[1] = 0
            if np.linalg.norm(along) < 2 * self.scale:
                continue
            along /= np.linalg.norm(along)
            out = (a + b) / 2 - centre
            out[1] = 0
            out -= along * np.dot(out, along)
            if np.linalg.norm(out) == 0:
                continue
            out /= np.linalg.norm(out)
            spans = []
            for p in (a, b, (a + b) / 2):
                nearest = None
                for c in cells([p, p + out * reach]):
                    for w in wall_grid.get(c, ()):
                        d = hit(p + np.array((0, lift, 0)), out, w)
                        if d is not None and d <= reach and (nearest is None or d < nearest):
                            nearest = d
                spans.append(nearest)
            if None in spans or max(spans) < SEAM * self.scale:
                continue
            gap = max(spans)
            middle = (a + b) / 2 + out * (gap / 2)
            nearby = [f for c in cells([middle]) for f in floor_grid.get(c, ())]
            found = ground_under(middle[0], middle[2], middle[1] + WALKABLE_STEP * self.scale, nearby)
            if found is not None and found[0] >= middle[1] - WALKABLE_STEP * self.scale:
                continue
            far_a, far_b = a + out * (gap + SEAM * self.scale), b + out * (gap + SEAM * self.scale)
            # same winding as the floor: a, b run along it, the bridge lies beyond
            added.append(((b, a, far_a), i))
            added.append(((b, far_a, far_b), i))
        for (p, q, r), i in added:
            t = self.kcl[i]
            self.kcl.append((p, q, r, t[3], t[4]))
            self.surfaces.append(self.surfaces[i])
        return len(added) // 2

    def match_drawn_floor(self):
        """Raise drivable collision where opaque ground covers it a few source units above. Each collision corner
        rises to the highest cover over it within FLOOR_MATCH, the same at every triangle sharing it, walls
        included: cutting the collision at the cover's outline left a riser with no wall between raised and
        unraised ground, which a kart caught on or slipped under (D.K.'s Jungle Parkway's banks, Bowser's Castle's
        corners)."""
        grid = defaultdict(list)
        cell = 128
        limit = FLOOR_MATCH * self.scale
        clearance = FLOOR_MATCH_MIN * self.scale

        for mi, vertices in self.triangles:
            material = self.mats[mi]
            if (material.polygon_attr >> 16) & 31 != 31 or np.any(self.textures.images[material.tex][..., 3] != 255):
                continue
            points = np.array([v[0] for v in vertices])
            n = np.cross(points[1] - points[0], points[2] - points[0])
            if n[1] <= 0 or n[1] < np.linalg.norm(n) * 0.8:
                continue
            low, high = points.min(0) // cell, points.max(0) // cell
            for x in range(int(low[0]), int(high[0]) + 1):
                for z in range(int(low[2]), int(high[2]) + 1):
                    grid[x, z].append((points, n / n[1]))

        margin = FLOOR_MATCH_MIN * self.scale

        def cover_height(cover, slope, p):
            """The cover's height over p, if p lies inside its outline by margin: a corner on the outline is
            where the cover meets something else (a wall's foot under its top), not under the cover."""
            corners = cover[:, [0, 2]]
            d = (corners[1, 0] - corners[0, 0]) * (corners[2, 1] - corners[0, 1]) - (corners[1, 1] - corners[0, 1]) * (corners[2, 0] - corners[0, 0])
            if d == 0:
                return None
            for i in range(3):
                a, b = corners[i], corners[(i + 1) % 3]
                edge = b - a
                length = np.hypot(*edge)
                if length == 0 or ((edge[0] * (p[2] - a[1]) - edge[1] * (p[0] - a[0])) * np.sign(d)) / length < margin:
                    return None
            return cover[0][1] - (slope[0] * (p[0] - cover[0][0]) + slope[2] * (p[2] - cover[0][2]))

        key = lambda p: (round(float(p[0]), 3), round(float(p[1]), 3), round(float(p[2]), 3))
        lift = {}
        for a, b, c, normal, attr in self.kcl:
            if kcl_type(attr) in (WALL, FALL, BOOST_RAMP) or normal[1] < 0.7:
                continue
            for p in (a, b, c):
                k = key(p)
                if k in lift:
                    continue
                best = 0.0
                for cover, slope in grid.get((int(p[0] // cell), int(p[2] // cell)), ()):
                    h = cover_height(cover, slope, p)
                    if h is not None and clearance < h - p[1] <= limit:
                        best = max(best, h - p[1])
                lift[k] = best

        # A corner of a triangle out in the open rises no more than clearance: a corner under a ledge lifted the
        # triangles round it off the road drawn there (Choco Mountain's last bend).
        for a, b, c, normal, attr in self.kcl:
            if kcl_type(attr) in (WALL, FALL, BOOST_RAMP) or normal[1] < 0.7:
                continue
            middle = (np.array(a) + np.array(b) + np.array(c)) / 3
            if not any(cover_height(cover, slope, middle) is not None
                       and clearance < cover_height(cover, slope, middle) - middle[1] <= limit
                       for cover, slope in grid.get((int(middle[0] // cell), int(middle[2] // cell)), ())):
                for p in (a, b, c):
                    lift[key(p)] = min(lift[key(p)], clearance)

        out = []
        for a, b, c, normal, attr in self.kcl:
            moved = [np.array(p, float) + (0, lift.get(key(p), 0.0), 0) for p in (a, b, c)]
            n = np.cross(moved[1] - moved[0], moved[2] - moved[0])
            length = np.linalg.norm(n)
            if length > 0 and any(lift.get(key(p), 0.0) for p in (a, b, c)):
                n /= length
                normal = -n if n @ normal < 0 else n
            out.append((*moved, normal, attr))
        self.kcl = out

    def fall_plane(self):
        """Lakitu comes for a kart under the course's height (func_802AAB4C): a floor of fall surface there, past
        the course. Over ground of the course's dry surface that lies under that height, the game uses the lowest
        height instead (Sherbet Land's snow tunnel): the high floor leaves out every FALL_CELL that ground reaches,
        and a second floor under the whole course catches a kart there."""
        points = np.array([v for t in self.kcl for v in t[:3]])
        low, high = points.min(0) - 200, points.max(0) + 200
        lowest = low[1] + 200 - FALL_DEPTH * self.scale
        up = np.array([0.0, 1.0, 0.0])

        def quad(x0, z0, x1, z1, y):
            a, b, c, d = (np.array(v, float) for v in ((x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)))
            return [(a, c, b, up, FALL << 8), (a, d, c, up, FALL << 8)]

        zones = []
        for zone in self.spec.rescue_zones:
            x0, z0, x1, z1, height = self.world(zone)
            clearance = BURIED_PROBE * self.scale
            pieces = [[dict(pos=v) for v in tri[:3]] for tri in quad(x0, z0, x1, z1, height)]
            for a, b, c, normal, attr in self.kcl:
                if normal[1] < 0.9 or kcl_type(attr) not in ROAD_KINDS:
                    continue
                p = np.array((a, b, c))
                lo, hi = p.min(0), p.max(0)
                if (lo[0] >= x1 or lo[2] >= z1 or hi[0] <= x0 or hi[2] <= z0
                        or hi[1] < height - clearance or lo[1] > height + clearance):
                    continue
                # The source compares the kart's center to the water height.
                # CTR can touch a rescue floor even through a shallow dry road.
                cover = [dict(pos=v) for v in p]
                cover = clip(cover, 'pos', 1, height - clearance, True)
                cover = clip(cover, 'pos', 1, height + clearance, False)
                if len(cover) >= 3:
                    pieces = [part for piece in pieces
                              for part in subtract_face(piece, [v['pos'] for v in cover], (2, 0), 1e-6)]
            zones.extend((*[v['pos'] for v in face], up, FALL << 8)
                         for piece in pieces for face in fan(piece) if area(face) > 1e-6)
        if self.spec.fall is None:
            return zones + quad(low[0], low[2], high[0], high[2], lowest)
        y = self.spec.fall * self.scale
        cell = FALL_CELL * self.scale
        columns, rows = int((high[0] - low[0]) // cell) + 1, int((high[2] - low[2]) // cell) + 1
        open_cells = set()
        for (a, b, c, n, _), surface in zip(self.kcl, self.surfaces):
            if surface == self.spec.dry and n[1] > 0.3 and min(a[1], b[1], c[1]) < y:
                xs, zs = (a[0], b[0], c[0]), (a[2], b[2], c[2])
                for i in range(int((min(xs) - low[0]) // cell), int((max(xs) - low[0]) // cell) + 1):
                    for j in range(int((min(zs) - low[2]) // cell), int((max(zs) - low[2]) // cell) + 1):
                        open_cells.add((i, j))
        if not open_cells:
            return zones + quad(low[0], low[2], high[0], high[2], y)
        out = zones + quad(low[0], low[2], high[0], high[2], lowest)
        active = {}
        for j in range(rows + 1):
            runs = {}
            i = 0
            while j < rows and i < columns:
                if (i, j) in open_cells:
                    i += 1
                    continue
                start = i
                while i < columns and (i, j) not in open_cells:
                    i += 1
                run = (start, i)
                runs[run] = active.pop(run, j)
            for (start, end), first_row in active.items():
                out += quad(low[0] + start * cell, low[2] + first_row * cell, low[0] + end * cell, low[2] + j * cell, y)
            active = runs
        return out

    # ---- route, spawns
    def water_collision(self):
        """Use the water mesh footprint at its rendered height for the rescue surface."""
        if self.spec.water is None:
            return []
        out = []
        for vs, _ in self.data.run(self.spec.water):
            a, b, c = [self.world(v[0]) for v in vs]
            # The global fall plane already covers the course's lowest water.
            if a[1] <= self.spec.fall * self.scale:
                continue
            n = np.cross(b - a, c - a)
            if n[1] < 0:
                b, c, n = c, b, -n
            out.append((a, b, c, n / np.linalg.norm(n), FALL << 8))
        return out

    def path_points(self, offset):
        seg6 = self.data.seg[mk64.SEG6]
        out = []
        while True:
            x, y, z, _ = struct.unpack_from('>3hH', seg6, offset + 8 * len(out))
            if x == -0x8000:
                return out
            out.append((x, y, z))

    def spawns(self, offset, count):
        seg6 = self.data.seg[mk64.SEG6]
        out = []
        for i in range(count):
            x, y, z, _ = struct.unpack_from('>3hH', seg6, offset + 8 * i)
            if x == -0x8000:
                break
            out.append((x, y, z))
        return out

    def cpu_route(self):
        """The CPU path, every ROUTE_STEP of it, each point with half the road's width there: the distance to
        the nearest wall or off-road across the way, on the ground under it."""
        points = [self.world(p) for p in self.path_points(self.spec.path)][::ROUTE_STEP]
        ground = [t for t in self.kcl if t[3][1] > 0.3]
        cells = {}
        for t in ground:
            xs, zs = [v[0] for v in t[:3]], [v[2] for v in t[:3]]
            for gx in range(int(min(xs) // 256), int(max(xs) // 256) + 1):
                for gz in range(int(min(zs) // 256), int(max(zs) // 256) + 1):
                    cells.setdefault((gx, gz), []).append(t)

        def road_at(p, top):
            found = ground_under(p[0], p[2], top, cells.get((int(p[0] // 256), int(p[2] // 256)), ()))
            return found is not None and kcl_type(found[1][4]) in ROAD_KINDS and abs(found[0] - top) < ROUTE_SEARCH

        route = []
        for i, p in enumerate(points):
            way = points[(i + 1) % len(points)] - points[i - 1]
            side = np.array([-way[2], 0.0, way[0]]) / max(math.hypot(way[0], way[2]), 1e-9)
            reach = []
            for sign in (1, -1):
                r = 0.0
                while r < MAX_HALF_WIDTH and road_at(p + side * sign * (r + RADIUS_STEP), p[1] + ROUTE_SEARCH / 2):
                    r += RADIUS_STEP
                reach.append(r)
            route.append((p, max(min(reach), MIN_HALF_WIDTH)))
        return route

    # ---- what the Mods screen and the sky show
    def sky_colours(self):
        return self.spec.sky or ((40, 90, 200), (150, 200, 240))

    def motion_context(self):
        return {}

    def source_ground(self):
        return self.kcl

    def picture(self):
        start, ahead = self.route[0][0], self.route[3][0]
        way = (ahead - start) * (1.0, 0.0, 1.0)
        way /= max(np.linalg.norm(way), 1.0)
        eye = start - way * 220 + (0.0, 150.0, 0.0)
        items = [(self.mats[mi], self.textures.images[self.mats[mi].tex].astype(float), [(p, uv, col) for p, uv, col, _ in tri])
                 for mi, tri in self.triangles]
        return track_picture.texels(mkds_view.draw(items, eye, ahead, *track_picture.RENDER, sky=self.sky_colours()))


FOLIAGE_ABOVE_GROUND = 30  # MKDS units: how far over its spawn the ground under a tree may lie
ROUTE_STEP = 2  # of the CPU path's points, about 20 MK64 units apart
ROUTE_SEARCH = 40  # MKDS units: how far over or under the path the road it runs on may be
RADIUS_STEP, MAX_HALF_WIDTH, MIN_HALF_WIDTH = 8.0, 600.0, 40.0  # MKDS units
ROAD_KINDS = {ROAD, BOOST_RAMP}


def main():
    ap = argparse.ArgumentParser(description='Convert a Mario Kart 64 course into an installed custom track package.')
    ap.add_argument('rom', help="the player's own Mario Kart 64 ROM (.z64, .n64 or .v64)")
    ap.add_argument('course', choices=sorted(COURSES), help='the course')
    add_build_arguments(ap)
    a = ap.parse_args()
    course = Course(n64.big_endian(open(a.rom, 'rb').read()), a.course)
    build(course, a, a.work or f'C:/t/mk64-{a.course}', 'mk64/' + a.course)


if __name__ == '__main__':
    main()
