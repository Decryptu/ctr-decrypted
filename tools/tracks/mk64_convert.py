"""Convert a Mario Kart 64 course from the player's own ROM into an installed custom track package.

  python tools/tracks/mk64_convert.py <rom.z64> mario_raceway --title "Mario Raceway" --disc <ctr-u.bin>

mk64.py reads the ROM; this file turns a course into what trackconv.build takes (docs/TRACK-SOURCES.md):
what the game draws, its collision with each surface as the KCL type that means the same, the CPU path as
the route, and the item boxes. Per-course facts (which display lists are drawn and how, which collide, the
height under which Lakitu comes) are the game's own, from src/racing/render_courses.c in the decompilation.
"""
import argparse, math, os, random, struct, sys
from collections import namedtuple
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
ROAD, OFF_ROAD, WEAK_OFF_ROAD, WALL, FALL, BOOST_RAMP = 0x00, 0x03, 0x02, 0x08, 0x0a, 0x12
ICE = 0x18  # no MKDS KCL type: trackconv gives it CTR's Icy Road
SURFACES = {
    0x01: ROAD, 0x02: ROAD, 0x03: ROAD, 0x04: ROAD, 0x05: ROAD, 0x06: ROAD, 0x07: OFF_ROAD, 0x08: OFF_ROAD,
    0x09: ICE, 0x0a: OFF_ROAD, 0x0b: WEAK_OFF_ROAD, 0x0c: ROAD, 0x0d: OFF_ROAD, 0x0e: ROAD, 0x0f: ROAD,
    0x10: ROAD, 0x11: ROAD, 0xfc: BOOST_RAMP, 0xfd: FALL, 0xfe: BOOST_RAMP, 0xff: ROAD,
}
SURFACE_DEFAULT = 0xff  # -1 as the s8 the game stores: walls and guard rails
NO_COLLISION_FLAG = 4  # a triangle whose three vertices all carry it is drawn only (add_collision_triangle)
FLOOR_FLAG, WALL_FLAG = 0x8000, 0x2000  # a section's flags: only its walls collide, or only its floors
SEAM = 1  # MK64 units: collision corners this close are one
BURIED_PROBE = 4  # MK64 units in front of a wall's top edge where the floor is looked for
FALL_DEPTH = 10  # Lakitu comes this far under the lowest collision, where a course sets no height of its own
FALL_CELL = 32  # MK64 units: the squares of the fall floor left out over dry ground under it
SNOW = 0x05
GRID_SIDE, GRID_FIRST, GRID_STEP = 20, 30, 20  # MK64 units

# How the course's own display lists are drawn: render mode, both sides or not
OPA, EDGE, XLU = 'opa', 'edge', 'xlu'


class Spec:
    """One course: its id in CourseTable, where its segment 6 holds its CPU path, item boxes and track sections, and
    what render_courses.c draws and collides with. Offsets and addresses are the game's, the same in every release."""
    def __init__(self, cid, title, path, boxes, sections, lists, draw=(), collide=(), fall=None, sky=None, skip=(), foliage=None, scale=None, dry=None, traffic=False, trains=False, ferry=False, rocks=False, piranhas=None, cows=False, palms=False, jungle=False):
        self.id, self.title, self.path, self.boxes, self.sections = cid, title, path, boxes, sections
        self.lists = lists  # (segment, offset, count, mode, both sides, rise): the arrays of section lists it draws
        self.draw = draw  # (display list, mode, both sides): what else render_<course> draws
        self.collide = collide  # (segment 7 list, surface): what collides besides the track sections
        self.fall = fall  # D_8015F8E4: Lakitu comes under this height; None: FALL_DEPTH under the lowest collision
        self.sky = sky  # sky_colors: top and horizon, each value's low byte
        self.skip = set(skip)  # segment 7 lists the game empties at 100cc and 150cc (nullify_displaylist)
        self.foliage = foliage  # Foliage, or None
        self.dry = dry  # a surface whose ground under fall keeps Lakitu to FALL_DEPTH under the course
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


def lit_colour(normal):
    """A lit vertex's colour: its normal (signed bytes where an unlit one keeps its colour) under ACTOR_LIGHT."""
    n = np.array([c - 256 if c > 127 else c for c in normal[:3]], float)
    n /= max(float(np.linalg.norm(n)), 1e-9)
    shade = min(255.0, ACTOR_AMBIENT + ACTOR_DIFFUSE * max(0.0, float(n @ ACTOR_LIGHT)))
    return (shade, shade, shade)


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
    # its sea rises and falls between -20 and 0 (course_update_water): baked at low tide, under the lap
    'koopa_troopa_beach': Spec(6, 'Koopa Troopa Beach', 0xb1a8, (0x18e78, 31), (0x18fd8, 106),
                               [(S6, 0x19328, 148, OPA, False, 0), (S6, 0x19578, 148, XLU, True, -20)],
                               draw=[(0x07009688, OPA, False), (0x070002c0, EDGE, True), (0x07009e70, XLU, True)],
                               fall=-20, sky=sky(48, 1688, 54136, 216, 7144, 32248), palms=True),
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
                           sky=sky(0, 2, 94, 209, 65, 23), traffic=True),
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
                               fall=-475, sky=sky(255, 174, 0, 255, 229, 124), ferry=True, jungle=True),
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


class Course:
    def __init__(self, rom, name):
        self.name = name
        self.spec = spec = COURSES[name]
        self.scale = spec.scale
        self.data = mk64.Course(rom, spec.id)
        self.textures = Textures()
        self.mats, self.material_index = [], {}
        self.triangles = []
        self.draw()
        self.surfaces = []  # each collision triangle's MK64 surface
        self.kcl = self.collision()
        self.ground_triangles = len(self.kcl)
        self.add_foliage()
        if spec.palms:
            self.add_palms()
        if spec.jungle:
            self.add_jungle_trees()
        self.kcl += self.fall_plane()
        self.route = self.cpu_route()
        self.item_boxes = [self.world(p) for p in self.spawns(*spec.boxes)]
        self.wood_boxes = []
        # the CPU path starts on the finish line; the route starts just past it, as MKDS's does
        (start, half), ahead = self.route[0], self.route[2][0]
        self.route = self.route[1:] + self.route[:1]
        way = (ahead - start) * (1.0, 0.0, 1.0)
        way /= np.linalg.norm(way)
        side = np.array([-way[2], 0.0, way[0]]) * half
        self.start_line = (start[0] + side[0], start[2] + side[2]), (start[0] - side[0], start[2] - side[2])
        self.start = (start, (0.0, math.degrees(math.atan2(way[0], way[2])), 0.0))
        # the grand prix grid (spawn_players.c, func_8003C0F0): two columns GRID_SIDE either side of the path's first
        # point, each kart GRID_STEP behind the one before, the first GRID_FIRST behind it
        self.grid = [((GRID_SIDE if i % 2 == 0 else -GRID_SIDE) * self.scale, (GRID_FIRST + GRID_STEP * i) * self.scale) for i in range(8)]
        # what MKDS has and MK64 does not
        self.loops, self.loop_road, self.cannons, self.cannon_targets = [], [], [], []
        self.hop_short_gaps = True  # MK64's karts carry over gaps CTR's clears only with a hop (Bowser's Castle's)
        self.patterns, self.overlays, self.far_mats, self.water_mats = {}, {}, set(), set()
        self.movers, self.mover_models, self.mover_patterns = [], {}, {}
        self.wall_models = set()  # flat mover models drawn at their own turn, not turned to the camera
        if spec.traffic:
            self.add_traffic()
        if spec.trains:
            self.add_trains()
            self.add_crossings()
        if spec.ferry:
            self.add_ferry()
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
        self.sea_colour = self.below_horizon = self.shortcut_opening = None
        self.credit = 'Nintendo, converted by Decrypt'
        self.game = 'Mario Kart 64'

    def world(self, p):
        return np.array(p, float) * self.scale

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
            if mode == OPA:  # an opaque surface shows its texels whole, whatever their alpha bit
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

    def add_list(self, address, mode, two_sided, drawn, rise=0):
        for vs, state in self.data.run(address, skip=self.spec.skip):
            key = tuple(id(v) for v in vs)
            if key in drawn:
                continue
            drawn.add(key)
            mi = self.material(state, mode, two_sided)
            if mi is None:
                continue
            # an N64 texture coordinate is in 1/32 texels, at G_TEXTURE's scale (0xffff: one)
            ks, kt = ((state['texture'][1] + 1) / 65536, (state['texture'][2] + 1) / 65536)
            self.triangles.append((mi, [(self.world((p[0], p[1] + rise, p[2])), (st[0] / 32 * ks, st[1] / 32 * kt), c[:3], None) for p, st, c, _ in vs]))

    def draw(self):
        drawn = set()  # a section list runs a list another runs too: each triangle once
        for seg, offset, count, mode, two_sided, rise in self.spec.lists:
            for i in range(count):
                self.add_list(n64.u32(self.data.seg[seg], offset + 4 * i), mode, two_sided, drawn, rise)
        for address, mode, two_sided in self.spec.draw:
            self.add_list(address, mode, two_sided, drawn)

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
                tris.append((index[key], [(tuple(self.world((np.array(p, float) + at) * scale)), (st[0] / 32 * ks, st[1] / 32 * kt), lit_colour(c) if lit else c[:3], None)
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
            for name, cars, ahead, lists, wheels, turn, length, width in TRAIN_CARS:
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
                self.triangles.append((mi, [(pos + self.world(p), (st[0] / 32 * ks, st[1] / 32 * kt), lit_colour(c) if lit else c[:3], None) for p, st, c, _ in vs]))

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

    def add_moles(self):
        """Moo Moo Farm's moles (MOLE_HOLES): a keyed picture at each hole, its frames a texture pattern."""
        seg6 = self.data.seg[mk64.SEG6]
        palette = mk64.rgba16(bytes(seg6[MOLE_TLUT:MOLE_TLUT + 512]))
        m = Material()
        m.name, m.pal, m.tex0 = 'mole', None, self.textures
        names = []
        for f in range(MOLE_FRAME_COUNT):
            at = MOLE_FRAMES + 0x800 * f
            names.append(f'mole{f}')
            self.textures.images[names[-1]] = mk64.decode_texture(bytes(seg6[at:at + 0x800]), mk64.FMT_CI, 1, 32, 64, palette)
        m.tex, m.width, m.height = names[0], 32, 64
        m.texmtx, m.teximage = (1.0, 1.0, 0.0, 0.0), (1 << 16) | (1 << 18)  # S repeats mirrored: the frame is half a mole
        m.polygon_attr = (31 << 16) | (1 << 6)
        h = MOLE_QUAD * MOLE_SCALE * self.scale
        quad = [((-h, -h, 0.0), (0.0, 64.0)), ((h, -h, 0.0), (64.0, 64.0)), ((h, h, 0.0), (64.0, 0.0)), ((-h, h, 0.0), (0.0, 0.0))]
        white = (255.0, 255.0, 255.0)
        tris = [(0, [(*quad[i], white, None) for i in (0, 1, 2)]), (0, [(*quad[i], white, None) for i in (0, 2, 3)])]
        key = ('mole', False, None)
        self.mover_models[key] = ([m], tris)
        self.mover_patterns[key] = (FramePattern({'mole': names}), None)  # a frame a key
        # a pop, a tick at a time: how far over its origin, and its frame
        pop, offset = [], 0.0
        while offset < MOLE_TOP:
            offset = min(offset + MOLE_RISE, MOLE_TOP)
            pop.append((offset, 0))
        pop += [(offset, 0)] * MOLE_STAY
        while offset > MOLE_LOW:
            offset = max(offset - MOLE_SINK, MOLE_LOW)
            pop.append((offset, 0))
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
                    triangles.append(([v[0] for v in vs], surface, flags))
        weld = seam_weld([c for tri, _, _ in triangles for c in tri])
        for corners, surface, flags in triangles:
            p = [np.array(weld[c], float) for c in corners]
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
            q = [self.world(x) for x in p]
            out.append((q[0], q[1], q[2], n, kind << 8))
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
        keep, surfaces = [], []
        for t, surface in zip(tris, self.surfaces):
            if kcl_type(t[4]) == WALL and abs(t[3][1]) < 0.5:
                top = max(v[1] for v in t[:3])
                edge = [v for v in t[:3] if v[1] >= top - 0.5 * self.scale]
                front = sum(edge) / len(edge) + t[3] * BURIED_PROBE * self.scale
                found = ground_under(front[0], front[2], top + SEAM * self.scale,
                                     cells.get((int(front[0] // 64), int(front[2] // 64)), ()))
                if found is not None and found[0] >= top - SEAM * self.scale:
                    continue
            keep.append(t)
            surfaces.append(surface)
        self.surfaces = surfaces
        return keep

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

        if self.spec.fall is None:
            return quad(low[0], low[2], high[0], high[2], lowest)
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
            return quad(low[0], low[2], high[0], high[2], y)
        out = quad(low[0], low[2], high[0], high[2], lowest)
        for j in range(rows):
            i = 0
            while i < columns:
                if (i, j) in open_cells:
                    i += 1
                    continue
                start = i
                while i < columns and (i, j) not in open_cells:
                    i += 1
                out += quad(low[0] + start * cell, low[2] + j * cell, low[0] + i * cell, low[2] + (j + 1) * cell, y)
        return out

    # ---- route, spawns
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
