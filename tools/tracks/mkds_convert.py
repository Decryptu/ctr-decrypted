"""Convert a Mario Kart DS course from the player's own ROM into an installed custom track package.

  python tools/tracks/mkds_convert.py <rom.nds> cross_course --title "Figure-8 Circuit"

Steps (docs/TRACK-CONVERTER.md): the course becomes CrashTeamEditor input (OBJ + MTL + textures +
presets), cte_headless turns that into a LEV and VRM, lev_patch adds what CrashTeamEditor does not
write, and package installs the result under its pin, which is printed.

Render geometry comes from course_model.nsbmd (textured, vertex coloured, drawn but never collided).
Collision comes from course_collision.kcl (invisible quadblocks carrying terrain, walls and checkpoints).
Start, finish line and route come from course_map.nkm.
"""
import argparse, copy, math, os, random, sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nds, nitro3d, mkdsmap, mkds_movers, mkds_objects, mkds_view, track_picture
from trackconv import *  # noqa: F403 (the other tools read helpers through this module too)

PICTURE_BACK, PICTURE_UP, PICTURE_AHEAD = 220, 150, 3  # MKDS units, and points of the route
# The start camera looks into the underside of the cannon ramp on this course.
PICTURE_VIEWS = {'pinball_course': ((-21, 1471, 1681), (-323, 1221, 2465))}
# A vehicle's tyres, from its object's config (0x21589a8 car, 0x2158a18 bus, 0x21589e0 truck): the axle's
# width, its height and how far before and behind the middle it is, in world units, and its size
TYRES = {'car_a': (12.3, 4.2, 11.0, 1.0), 'bus_a': (22.2, 7.5, 31.0, 2.0), 'truck_a': (13.6, 4.7, 20.0, 1.2)}
MODEL_TO_WORLD = 16.0  # course models are drawn 16 times larger than their stored size

DARK_HORIZON = 48
# Blocks' joins can round a pixel apart, and on a white sky that pixel flashes: a walled-in course's ground colour
BELOW_HORIZON = {'old_choco_64': (98, 66, 34)}
# ---------------------------------------------------------------- course

# Scenery objects that never move, and the model each draws. A course keeps its models in its own
# archive; an object whose model is missing there is reported and left out.
SCENERY = {
    0x12d: 'yoshi_tree', 0x12e: 'BeachTree1', 0x12f: 'earthen_pipe1', 0x130: 'opa_tree1', 0x131: 'OlgPipe1',
    0x132: 'OlgMush1', 0x133: 'of6yoshi1', 0x134: 'cow', 0x136: 'mini_dokan', 0x138: 'GardenTree1',
    0x13a: 'CrossTree1', 0x13e: 'Bank_Tree1', 0x142: 'MarioTree3', 0x145: 'TownTree1', 0x146: 'Snow_Tree1',
    0x148: 'DeTree1', 0x14b: 'KinoHouse1', 0x14c: 'KinoHouse2', 0x14d: 'KinoMount1', 0x14e: 'KinoMount2',
    0x14f: 'olaTree1c', 0x150: 'osaTree1c', 0xcb: 'gear_black', 0x191: 'kuribo', 0x1a6: 'ob_pakkun_sf', 0x153: 'om6Tree1',
    0x199: 'choropu', 0x1ac: 'crab', 0x1ad: 'sun', 0x135: 'NsCannon1', 0x155: 'Of6Tree1', 0x156: 'Of6Tree1', 0x19d: 'sman_bottom', 0x140: 'chandelier',
    0x1a7: 'poo', 0x13d: 'teresa', 0x151: 'picture1', 0x152: 'picture2', 0x13c: 'bakubaku', 0x19e: 'kanoke_64', 0x1a0: 'basabasa', 0x157: 'TownMonte',
    0x1a1: 'NsKiller1', 0x1b2: 'sanbo_b', 0x1aa: 'PakkunBody',
}
# What MKDS draws as parts of one object: each part is an object of its own here, this far over the first
SNOWMAN_HEAD, POKEY_BODY, POKEY_HEAD, PIRANHA_HEAD = range(0x10000, 0x10004)
FIRE_PLANT_SHOT = 0x10004
COFFIN = 0x10005  # a coffin's own box, its lid opening while its bats come out; the object itself is its bats
PIRANHA_MOUTH = 0x10006  # a fire plant's head itself: PakkunZHead is only a flat disc behind it
DRUM = 0xd2
STACKED_ID = SNOWMAN_HEAD
STACKED = {0x19d: [(SNOWMAN_HEAD, 19)], 0x1b2: [(POKEY_BODY, 40), (POKEY_BODY, 66), (POKEY_HEAD, 92)], 0x1aa: [(PIRANHA_HEAD, 70), (PIRANHA_MOUTH, 70)], 0x19e: [(COFFIN, 0)]}
# A scenery model's texture pattern frame (MapObj/<model>.nsbtp): a cow's is its setting 0 (0x209192c), a
# Delfino Square onlooker's one at random (0x209f928, None here)
SCENERY_PATTERNS = {'cow': 0, 'TownMonte': None}
SCENERY.update({SNOWMAN_HEAD: 'sman_top', POKEY_BODY: 'sanbo_b', POKEY_HEAD: 'sanbo_h', PIRANHA_HEAD: 'PakkunZHead'})
# A Pokey walks its path as one, and a fire plant's shots run along its own
POKEY_OBJECT = 0x1b2
POKEY_MOVER = mkds_movers.Mover('sanbo_b', (mkds_movers.PATH, mkds_movers.BACK_AND_FORTH), None, 3)
POKEY_PARTS = {POKEY_BODY: POKEY_MOVER, POKEY_HEAD: POKEY_MOVER._replace(model='sanbo_h')}
FIRE_PLANT, FIRE_PLANT_SHOTS = 0x1aa, ('FireBall',)
FIRE_PLANT_MOVER = mkds_movers.Mover('FireBall', (mkds_movers.KEYS, 'fire_plant'))
COFFIN_MOVER = mkds_movers.Mover('kanoke_64', (mkds_movers.KEYS, 'coffin_lid'))
CHAIN_CHOMPS = {0x196, 0x1a5}
# What a kart hitting it gets is the game's reaction to another object: bats are let out by their spawners,
# a fire plant's shot and a Pokey's parts are of the object they belong to (mkds_objects.REACTION)
# A snowman's head stands on its body and bursts with it (Mover.c, MOVER_STRUCK_BURST_HEAD)
SNOWMAN_HEAD_MOVER = mkds_movers.Mover('sman_top', (mkds_movers.STILL,), 0)  # the body's cylinder is the whole snowman's
STRUCK_AS = {SNOWMAN_HEAD: mkds_movers.BURST_HEAD}
REACTS_AS = {0x1a0: 0x19f, 0x19e: 0x19f, FIRE_PLANT_SHOT: 0x1ab, POKEY_BODY: POKEY_OBJECT, POKEY_HEAD: POKEY_OBJECT, SNOWMAN_HEAD: 0x19d}
SUN = 0x1ad
FLARE_MODEL, FLARE_COURSE = 'fireball2', 'stadium_course'  # a sun's flares are effects with no model: Wario Stadium's fire stands in
BOUND = 0x1a8
GEAR, WHITE_GEAR_SETTING = 0xcb, 5  # a Tick-Tock Clock gear is white where this setting of it is 0
HANGING_MODELS = {'gear_black', 'gear_white', 'chandelier', 'teresa', 'picture1', 'picture2', 'basabasa', 'kamome', 'sun', 'bakubaku'}  # the rest stand on the ground, however far under them their origin lies
WALL_MODELS = {'picture1', 'picture2'}  # flat, but they hang on a wall (MKDS's 0x209ec80 only animates them): turned, they sank into it
FLAT_MODEL = 1  # a model this thin is a billboard
BURNER = 0x1a4
WOOD_BOX = 0x67
HOLE_LIFT = 1
HOLES = {0x1a7: 'hole', 0x199: 'hole', 0x196: 'wanwan_kui'}  # what a Rocky Wrench and a Monty Mole come out of, flat on the ground, and a Chain Chomp's stake
START_CLEAR = 700  # no solid object this close to the start line
# What moves in MKDS stands still here, at its placed spot: the game's track collision is static, and a
# course without its big obstacles is worse than one with them at rest. (id: model, solid, lift) in
# STILL_OBJECTS: solid gives it walls round its box, lift raises it clear of the road.
STILL_OBJECTS = {
    0xcd: ('second_hand', True, 0), 0xcf: ('pendulum', True, 0), 0xce: ('test_cylinder', True, 0), 0xd2: ('dram', True, 0), 0x1a9: ('flipper', True, 0),
    0x1a8: ('bound', True, 0), 0xd: ('puddle', False, 1), 0x195: ('bus_a', True, 0), 0x19a: ('car_a', True, 0), 0x19c: ('truck_a', True, 0),
    0x192: ('rock', True, 0), 0x1b1: ('rock2', True, 0), 0x196: ('wanwan', True, 0), 0x1a5: ('wanwan', True, 0),
    0x1a3: ('move_tree', True, 0), 0x193: ('dossun', False, 0), 0x154: ('RainStar', False, 0), 0x158: ('airship', False, 0),
    0x149: ('BankEgg1', False, 0), 0x19e: ('kanoke_64', True, 0),
}
MIRRORED_BY_SETTING = {0x1a9}  # Waluigi Pinball's flippers: one model, a left and a right
GROUNDED_STILL = {'wanwan': 28, 'rock': 28, 'rock2': 28, 'bound': 10}  # how far their origin is over their foot
# Scenery that karts drive on, and the radius of its flat top in its model. Tick-Tock Clock's turning
# cogs carry the road over a pit, in no collision of the course's own, and Bowser Castle's turning
# room is the floor of its first hall.
FLOOR_OBJECTS = {0xcb: 300, 0xd0: 472}
# Tick-Tock Clock's two upright wheels at its end, which a kart may drive onto: their radius and thickness,
# from the object's own collision (0x20e0764)
WHEELS = {0xce: (299, 50)}
FLOOR_MODELS = {}
# Delfino Square's drawbridge, which rises and falls in MKDS: its two halves stand a little open, each
# a ramp of dash panels that throws a kart over the top. Each half's own width and length, and the
# model's parts: its chains and posts run up to towers the course does not have, so only the deck stays.
OPEN_BRIDGE, OPEN_BRIDGE_WIDTH, OPEN_BRIDGE_LENGTH, OPEN_BRIDGE_ANGLE = 0xcc, 180, 350, 12
OPEN_BRIDGE_TOP = 60
OPEN_BRIDGE_LEFT_OUT = {'Bkusari'}
# Bowser Castle's slabs that slide over the lava, each a floor at its placed height. The model's top is at
# its height 0: half its width and depth.
SLAB_OBJECT, SLAB_HALF_WIDTH, SLAB_HALF_DEPTH = 0xca, 400, 175
# Bowser Castle's turning log: a kart rides along its top. Its model stands along -y from its end.
ROTARY_BRIDGE, ROTARY_BRIDGE_UP = 0xd1, 0.5
BRIDGE_RAIL = 64
WATER_NEAR, WATER_NEAR_CELL = 700, 240  # MKDS units: how far from the route a sheet takes small blocks, and their size
WATER_OBJECTS = {0x01, 0x03, 0x06, 0x09}  # the sheet of water round a course, one per course
DEPTH_ONLY_WATER = {'Zwater'}  # a water model's part that MKDS draws for the depth buffer alone
WATER_UNDER_ROUTE = 16
WATER_KEEPS_BELOW = 8
ROAD_KINDS = {0x00, 0x01, 0x06, 0x07, 0x0d, 0x12, 0x13, 0x14}
# Rainbow Road's rising ring: road half as wide as a kart turns at speed, so it takes edges here
EDGED_ROAD = {'rainbow_course': (-100, 2300, 800)}
EDGE_PROBE = 12  # how far past an edge there is no road, for it to be open
# LEV bounds of the jump across Rainbow Road's last bend, from the F7 capture.
# The course-wide fall plane lies below this opening.
SHORTCUT_OPENINGS = {'rainbow_course': ((9000, -2200, -200), (11200, 0, 2200))}


def disc(pos, radius, others):
    """A flat round floor at pos, as upward-facing KCL triangles. Floors overlap as cogs do, at different
    heights, and each stops where it meets one of others (pos, radius), so a kart has one ground there."""
    ring = []
    for i in range(24):
        way = np.array([math.cos(i * math.pi / 12), 0.0, math.sin(i * math.pi / 12)])
        reach = radius
        for other, other_radius in others:
            apart = (other - pos) * (1.0, 0.0, 1.0)
            length = np.linalg.norm(apart)
            towards = way @ apart / length
            if towards > 0:  # the two circles' common chord is this far from pos
                reach = min(reach, (length ** 2 + radius ** 2 - other_radius ** 2) / (2 * length) / towards)
        ring.append(pos + way * reach)
    return [(pos, ring[(i + 1) % 24], ring[i], np.array([0.0, 1.0, 0.0]), KCL_ROAD << 8) for i in range(24)]


WHEEL_SIDES = 32


def wheel(top, axis, radius, thickness):
    """A wheel turning on its axis, as KCL triangles: its rim, road where it faces up and wall where it
    faces sideways, and its two flat faces as walls. Turning about its axis it keeps its shape, so static
    collision holds it while its model turns (MKDS: 0x20e0764, the top face at the object's position)."""
    axis = axis / np.linalg.norm(axis)
    side = np.cross(axis, (0.0, 1.0, 0.0) if abs(axis[1]) < 0.9 else (1.0, 0.0, 0.0))
    side /= np.linalg.norm(side)
    other = np.cross(axis, side)
    bottom = top - axis * thickness
    ring = [math.cos(2 * math.pi * i / WHEEL_SIDES) * side + math.sin(2 * math.pi * i / WHEEL_SIDES) * other for i in range(WHEEL_SIDES)]
    tris = []

    def face(a, b, c, outward, kind):
        n = np.cross(b - a, c - a)
        if np.dot(n, outward) < 0:
            b, c, n = c, b, -n
        tris.append((a, b, c, n / max(np.linalg.norm(n), 1e-9), kind << 8))

    for i in range(WHEEL_SIDES):
        r0, r1 = ring[i], ring[(i + 1) % WHEEL_SIDES]
        out = (r0 + r1) / 2
        if out[1] < -0.5:
            continue  # its underside is never reached
        kind = KCL_ROAD if out[1] > 0.5 else KCL_WALL
        a, b, c, d = bottom + r0 * radius, bottom + r1 * radius, top + r1 * radius, top + r0 * radius
        face(a, b, c, out, kind)
        face(a, c, d, out, kind)
        face(top, top + r0 * radius, top + r1 * radius, axis, KCL_WALL)
        face(bottom, bottom + r1 * radius, bottom + r0 * radius, -axis, KCL_WALL)
    return tris


def placed_wheel(object_id, pos, rot, size):
    """A WHEELS object as it is placed, as KCL triangles."""
    radius, thickness = WHEELS[object_id]
    return turning(wheel(pos, rotate(np.array([0.0, 1.0, 0.0]), rot), radius * size[0], thickness * size[1]))


def floor_discs(nkm):
    """The FLOOR_OBJECTS a course places, as KCL triangles."""
    floors = [(pos, FLOOR_OBJECTS[object_id] * size[0]) for object_id, pos, _, size in mkdsmap.placed_objects(nkm) if object_id in FLOOR_OBJECTS]
    return [t for floor in floors for t in disc(*floor, [other for other in floors if other is not floor])]


def log_road(arc, pos, rot):
    """The road on Bowser Castle's turning log: its own upper faces, as KCL triangles. A flat strip as wide
    as the log rides on air at its edges."""
    out = []
    for _, tri in nitro3d.Model(arc['MapObj/rotary_bridge.nsbmd']).triangles():
        a, b, c = [pos + rotate(np.array(v[0]) * MODEL_TO_WORLD, rot) for v in tri]
        n = np.cross(b - a, c - a)
        n = n / max(np.linalg.norm(n), 1e-9)
        if n[1] > ROTARY_BRIDGE_UP:
            out.append((a, b, c, n, KCL_ROAD << 8))
    return out


def built_road(arc, nkm):
    """Road the converter adds where MKDS has a moving thing: what collision_check takes as ground."""
    out = floor_discs(nkm)
    for object_id, pos, rot, size in mkdsmap.placed_objects(nkm):
        if object_id == ROTARY_BRIDGE:
            out += log_road(arc, pos, rot)
        elif object_id in WHEELS:
            out += placed_wheel(object_id, pos, rot, size)
    return out


def road_edges(kcl, loops, place):
    """Low walls along the road's open edges inside place, (x, z, radius): KCL triangles. An edge is open
    when no road lies just past it: neighbouring KCL triangles need not share their corners exactly, and
    the road goes on into a loop, which has no collision (Course.loops)."""
    if place is None:
        return []
    road = [t for t in kcl if mkdsmap.kcl_type(t[4]) in ROAD_KINDS]
    ground = [t for t in road + loops if abs(t[3][1]) > 0.01]
    walls = []
    lift = np.array([0.0, EDGE_HEIGHT, 0.0])
    for t in road:
        for p, q, other in ((t[0], t[1], t[2]), (t[1], t[2], t[0]), (t[2], t[0], t[1])):
            middle = (p + q) / 2
            if math.hypot(middle[0] - place[0], middle[2] - place[1]) >= place[2]:
                continue
            along = q - p
            out = np.array([along[2], 0.0, -along[0]]) / max(math.hypot(along[0], along[2]), 1e-9)
            if np.dot(out, other - middle) > 0:
                out = -out
            past = middle + out * EDGE_PROBE
            level = middle[1] - (t[3][0] * out[0] + t[3][2] * out[2]) * EDGE_PROBE / t[3][1]  # the slope goes on past it
            found = ground_under(past[0], past[2], max(middle[1], level) + EDGE_PROBE, ground)
            if found is None or level - found[0] > EDGE_PROBE:
                walls += wall_quad(p, q, lift, middle - out)
    return walls


class LayeredWater:
    """The texture of a water sheet: MKDS draws its sparkle (waterA, see-through but for its foam) over
    its water (waterC). The two sorted against each other and against the sea bed as the view turned,
    so they are one opaque texture here."""

    def __init__(self, top, under):
        self.top, self.under = top, under

    def decode(self, tex, pal):
        top = self.top.decode(tex, pal)
        under = self.under[0].decode(self.under[1].tex, self.under[1].pal)
        ys = np.arange(top.shape[0]) * under.shape[0] // top.shape[0]
        xs = np.arange(top.shape[1]) * under.shape[1] // top.shape[1]
        under = under[ys][:, xs]
        out = np.where(top[..., 3:] > 127, top, under)
        out[..., 3] = 255
        return out


class WholeTyre:
    """A tyre's quarter texture, mirrored into the whole tyre (tyre_model)."""
    def __init__(self, tex0):
        self.tex0 = tex0

    def decode(self, tex, pal):
        q = np.asarray(self.tex0.decode(tex, pal))
        # the quarter's hub is at its right edge and its top edge: mirrored right and above
        bottom = np.concatenate([q, q[:, ::-1]], axis=1)
        return np.concatenate([bottom[::-1], bottom], axis=0)


def tyre_model(arc, name):
    """A vehicle's tyres. MKDS draws one car_tire model, an axle, twice under the body: at (0, height, +along)
    and (0, height, -along), stretched across by width and grown by size (TYRES), and turns it about its
    own x 0x600 a tick (0x20e2a00). -> (its materials, its triangles about its own middle, (height, along))."""
    tyre = nitro3d.Model(arc['MapObj/car_tire.nsbmd'])
    tex0 = nitro3d.load_tex0(arc['MapObj/car_tire.nsbmd'])
    for m in tyre.mats:
        # Its texture is a quarter tyre that MKDS mirrors both ways into a whole one. Mirrored by
        # the item model's tiling, the halves met back to front: the whole tyre is baked instead.
        m.tex0 = WholeTyre(tex0)
        m.width, m.height = 2 * m.width, 2 * m.height
        m.teximage &= ~0xf0000  # no repeat, no mirror
    width, height, along, size = TYRES[name]
    tris = [(mi, [(tuple(np.array(v[0]) * MODEL_TO_WORLD * (width, size, size)), v[1], v[2], v[3]) for v in tri]) for mi, tri in tyre.triangles()]
    return list(tyre.mats), tris, (height, along)


class Course:
    def __init__(self, rom_files, name, scale):
        arc = nds.carc(rom_files[f'data/Course/{name}.carc'])
        tex = nds.carc(rom_files[f'data/Course/{name}Tex.carc'])
        self.name = name
        self.flare_arc = nds.carc(rom_files[f'data/Course/{FLARE_COURSE}.carc'])
        self.model = nitro3d.Model(arc['course_model.nsbmd'])
        self.kcl = mkdsmap.kcl(arc['course_collision.kcl'])
        ramps = [t for t in self.kcl if kcl_type(t[4]) == KCL_BOOST_RAMP and t[3][1] > 0.3]
        if ramps:
            wall_types = {ty for ty, info in COLLISION.items() if info[0] == 'col_wall'}
            self.kcl = [t for t in self.kcl if kcl_type(t[4]) not in wall_types or not ramp_skirt(t, ramps, 1.5)]
        self.mud_variants = KCL_MUD
        # no collision: a flight carries a kart past these (find_flights)
        self.loop_road = [t for t in self.kcl if mkdsmap.kcl_type(t[4]) == KCL_LOOP]
        self.loops = [t for t in self.loop_road if t[3][1] < LOOP_ROAD]
        self.kcl = [t for t in self.kcl if not (mkdsmap.kcl_type(t[4]) == KCL_LOOP and t[3][1] < LOOP_ROAD)]
        self.cannons = [t for t in self.kcl if mkdsmap.kcl_type(t[4]) == KCL_CANNON]
        self.nkm = mkdsmap.nkm(arc['course_map.nkm'])
        self.route = mkdsmap.cpu_route(self.nkm)
        self.item_boxes = mkdsmap.item_boxes(self.nkm)
        self.wood_boxes = [pos for object_id, pos, _, _ in mkdsmap.placed_objects(self.nkm) if object_id == WOOD_BOX]
        # some courses keep their textures inside the model file
        course_tex0 = nitro3d.load_tex0(tex['course_model.nsbtx'] if 'course_model.nsbtx' in tex else arc['course_model.nsbmd'])
        for m in self.model.mats:
            m.tex0 = course_tex0
        self.mats = list(self.model.mats)
        pattern = nitro3d.TexturePattern(arc['course_model.nsbtp']) if 'course_model.nsbtp' in arc else None
        self.patterns = {mi: pattern for mi, m in enumerate(self.mats) if pattern is not None and pattern.keys.get(m.name)}
        self.triangles = [(mi, [(np.array(pos) * MODEL_TO_WORLD, uv, col, nrm) for pos, uv, col, nrm in tri])
                          for mi, tri in self.model.triangles()]
        self.overlays = self.find_overlays()
        self.ground_triangles = len(self.kcl)  # the course is centred on these, without the scenery's pillars
        self.baked = {}  # model name: (model, its first material)
        self.add_scenery(arc)
        self.sky = None
        if 'course_model_V.nsbmd' in arc and 'course_model_V.nsbtx' in tex:
            self.sky = (nitro3d.Model(arc['course_model_V.nsbmd']), nitro3d.load_tex0(tex['course_model_V.nsbtx']))
        self.far_mats = set()
        self.water_mats = set()
        self.sea_colour = None  # what lies under the horizon, on a course with a sea
        self.add_water(arc)
        self.add_backdrop(MAX_COORD / scale)
        self.files = rom_files
        (x1, z1), (x2, z2), _, _ = mkdsmap.checkpoints(self.nkm)[0]
        self.start_line = (x1, z1), (x2, z2)
        self.start = mkdsmap.start_positions(self.nkm)[0]
        self.grid = None  # trackconv's MKDS grid
        self.cannon_targets = mkdsmap.cannons(self.nkm)
        self.shortcut_opening = SHORTCUT_OPENINGS.get(name)
        self.wall_models = WALL_MODELS
        self.below_horizon = BELOW_HORIZON.get(name) or self.sea_colour  # a course with a sea has water under the horizon
        self.credit = 'Nintendo, converted by Decrypt'
        self.game = 'Mario Kart DS'
        # MKDS's own collision and the road built where it has a moving thing: what collision_check.py compares with
        self.source = mkdsmap.kcl(arc['course_collision.kcl']) + built_road(arc, self.nkm)

    def source_ground(self):
        return self.source

    def motion_context(self):
        """What mkds_movers.place needs of the course for the objects it runs tick by tick."""
        routes = mkdsmap.all_object_paths(self.nkm)
        route_points = np.array([p for p, _ in self.route])
        return {
            'chain': 'wanwan_chain', 'flare': FLARE_MODEL, 'crate': mkds_movers.ITEM_BOX,
            'forward': lambda m: rotate(np.array([0.0, 0.0, 1.0]), m['rot']),
            'nearest_route': lambda p: route_points[np.argmin(np.linalg.norm(route_points - p, axis=1))],
            'fire_paths': lambda m: [routes[n].points for n in m['settings'][:7] if n < len(routes)],
            'drums': [(np.array(p, float), st) for (o, p, _, _), st in zip(mkdsmap.placed_objects(self.nkm), mkdsmap.all_object_settings(self.nkm)) if o == DRUM],
        }

    def find_overlays(self):
        """Translucent decals that lie on the course's floor: arrow panels, tree shadows. A level texel is
        solid or clear, so such a texture is blended here over what lies under it. MKDS draws them in
        the plane of that floor, which depth testing cannot, so those rise by OVERLAY_LIFT.
        -> {material: the colour under it}"""
        corners = np.array([[v[0] for v in tri] for _, tri in self.triangles])
        materials = np.array([mi for mi, _ in self.triangles])
        tint = np.array([np.mean([v[2] for v in tri], axis=0) for _, tri in self.triangles]) / 255
        a, b, c = corners[:, 0], corners[:, 1], corners[:, 2]
        area = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
        overlays = {}
        for mi in np.unique(materials):
            m = self.mats[mi]
            alpha = m.tex0.decode(m.tex, m.pal)[..., 3]
            if ((alpha > OVERLAY_MIN_ALPHA) & (alpha <= ALPHA_SOLID)).mean() < OVERLAY_SHARE:
                continue
            found = []
            for centre in corners[materials == mi].mean(1):
                with np.errstate(divide='ignore', invalid='ignore'):
                    u = ((b[:, 2] - c[:, 2]) * (centre[0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (centre[2] - c[:, 2])) / area
                    v = ((c[:, 2] - a[:, 2]) * (centre[0] - c[:, 0]) + (a[:, 0] - c[:, 0]) * (centre[2] - c[:, 2])) / area
                    w = 1 - u - v
                    gap = centre[1] - (u * a[:, 1] + v * b[:, 1] + w * c[:, 1])
                inside = (u >= 0) & (v >= 0) & (w >= 0) & (materials != mi) & (np.abs(gap) < OVERLAY_GAP)
                if inside.any():
                    near = np.flatnonzero(inside)[np.abs(gap[inside]).argmin()]
                    found.append((abs(gap[near]), near))
            if len(found) * 2 < (materials == mi).sum():
                continue
            colours = []
            for _, near in found:
                under = self.mats[materials[near]]
                colours.append(under.tex0.decode(under.tex, under.pal)[..., :3].reshape(-1, 3).mean(0) * tint[near])
            overlays[int(mi)] = tuple(np.mean(colours, axis=0))
            if np.median([g for g, _ in found]) < OVERLAY_LIFT:
                self.triangles = [(i, [(p + (0.0, OVERLAY_LIFT, 0.0), *rest) for p, *rest in tri] if i == mi else tri) for i, tri in self.triangles]
        return overlays

    def add_water(self, arc):
        """Bake the course's sheet of water: an object in MKDS, a flat layer (waterA) under a moving one (waterC)."""
        for object_id, pos, rot, size in mkdsmap.placed_objects(self.nkm):
            if object_id not in WATER_OBJECTS:
                continue
            file = next((f for end in ('waterA.nsbmd', 'waterC.nsbmd') for f in arc if f.endswith(end)), None)
            if file is None:
                print(f'water: object {object_id:#x} has no model in this course')
                continue
            model = nitro3d.Model(arc[file])
            tex0 = nitro3d.load_tex0(arc[file])
            lower = file.replace('waterA', 'waterC')
            if lower != file and lower in arc:
                lower_mat = next(m for m in nitro3d.Model(arc[lower]).mats if m.name not in DEPTH_ONLY_WATER)
                tex0 = LayeredWater(tex0, (nitro3d.load_tex0(arc[lower]), lower_mat))
            first = len(self.mats)
            sea = next(m for m in model.mats if m.name not in DEPTH_ONLY_WATER)
            self.sea_colour = tuple(tex0.decode(sea.tex, sea.pal)[..., :3].reshape(-1, 3).mean(0))
            for m in model.mats:
                m.tex0 = tex0
                m.polygon_attr |= 1 << 6  # seen from under it too: a kart falls in before it is lifted out
                self.far_mats.add(len(self.mats))
                self.water_mats.add(len(self.mats))
                self.mats.append(m)
            tris = [(mi, tri) for mi, tri in model.triangles() if model.mats[mi].name not in DEPTH_ONLY_WATER]
            # A flat sheet rises and falls in MKDS: Cheep Cheep Beach's tide stands over the sand at its
            # placed height. Baked, it stays out at low tide, under the lap, and no further: Delfino
            # Square's sea lies above the basin's floor, under the road.
            heights = [pos[1] + v[0][1] * MODEL_TO_WORLD * size[1] for _, tri in tris for v in tri]
            drop = 0.0
            if max(heights) - min(heights) < 1:
                drop = max(0.0, max(heights) - (min(p[1] for p, _ in self.route) - WATER_UNDER_ROUTE))
                # What lies under the opaque sheet is never seen, unless a block of it fails beside the
                # camera, and then it is a black floor where the sky under the horizon is the sea's colour.
                surface = max(heights) - drop
                self.triangles = [(mi, tri) for mi, tri in self.triangles if max(v[0][1] for v in tri) >= surface - WATER_KEEPS_BELOW]
            # Where a kart comes near, a sheet takes road-sized blocks: a block larger than the near
            # stage's depth has all its corners far from a camera over its middle, so it is drawn
            # by the far stage, which does not clip, and the water vanishes as the view turns.
            near = {}
            for mi, tri in tris:
                placed = [(pos + rotate_y(np.array(v[0]) * MODEL_TO_WORLD * size, rot[1]) - (0, drop, 0), v[1], v[2], v[3]) for v in tri]
                for piece, close in self.split_water(placed):
                    index = first + mi
                    if close:
                        if mi not in near:
                            near[mi] = len(self.mats)
                            self.mats.append(copy.copy(self.mats[first + mi]))
                            self.far_mats.discard(near[mi])
                        index = near[mi]
                    self.triangles.append((index, piece))

    def split_water(self, tri):
        """A triangle of a water sheet, halved until its pieces are WATER_NEAR_CELL long where a kart
        comes within WATER_NEAR of them. -> (corners, whether a kart comes near), for each piece."""
        route = np.array([p for p, _ in self.route])
        route = np.array([a + (b - a) * t / 8 for a, b in zip(route, np.roll(route, -1, 0)) for t in range(8)])[:, [0, 2]]
        done, todo = [], [tri]
        while todo:
            t = todo.pop()
            corners = np.array([v[0] for v in t])[:, [0, 2]]
            middle = corners.mean(0)
            reach = np.linalg.norm(corners - middle, axis=1).max()
            close = np.linalg.norm(route - middle, axis=1).min() - reach < WATER_NEAR
            lengths = [np.linalg.norm(corners[i] - corners[i - 1]) for i in range(3)]
            longest = int(np.argmax(lengths))
            if not close or lengths[longest] <= WATER_NEAR_CELL:
                done.append((t, close))
                continue
            a, b, c = t[longest - 1], t[longest], t[(longest + 1) % 3]
            mid = tuple((np.array(p, float) + np.array(q, float)) / 2 for p, q in zip(a, b))
            todo += [[a, mid, c], [mid, b, c]]
        return done

    def add_backdrop(self, limit):
        """Bake the backdrop: hills, woods, walls, clouds. A model of one flat colour is only a sky, which
        the level's gradient stands for at no cost in blocks."""
        if self.sky is None:
            return
        model, tex0 = self.sky
        if len(model.mats) == 1 and len(np.unique(tex0.decode(model.mats[0].tex, model.mats[0].pal).reshape(-1, 4), axis=0)) == 1:
            return
        tris = model.triangles()
        kcl = np.array([v for t in self.kcl[:self.ground_triangles] for v in t[:3]])
        centre = (kcl.min(0) + kcl.max(0)) / 2
        # What lies round the course stays where it is, so it keeps clear of the course as in MKDS; only
        # what is past that closes in, on each axis, up to what LEV positions hold. Scaled evenly,
        # a backdrop's walls came to stand in the course's rooms.
        points = np.array([v[0] for _, tri in tris for v in tri]) * MODEL_TO_WORLD - centre
        reach = np.abs(points).max(0)
        edge = 0.98 * limit
        near = np.minimum(np.abs(kcl - centre).max(0) * 1.02, edge * 0.95)

        def fit(p):
            d = p - centre
            a = np.abs(d)
            far = (a > near) & (reach > edge)
            out = np.where(far, near + (a - near) * (edge - near) / np.maximum(reach - near, 1e-6), a)
            return centre + np.sign(d) * out
        first = len(self.mats)
        for m in model.mats:
            m.tex0 = tex0
            self.far_mats.add(len(self.mats))
            self.mats.append(m)
        for mi, tri in tris:
            self.triangles.append((first + mi, [(fit(np.array(v[0]) * MODEL_TO_WORLD), v[1], v[2], v[3]) for v in tri]))

    def add_scenery(self, arc):
        """Bake the static objects into the drawn mesh and give each a solid pillar.

        Most are one flat quad that MKDS turns to the camera. Level blocks cannot turn, so such a
        billboard is drawn as two crossed quads, seen from both sides.
        """
        loaded = {}
        ground = [t for t in self.kcl if t[3][1] > 0.1]
        missing = set()
        placed = list(zip(mkdsmap.placed_objects(self.nkm), mkdsmap.all_object_settings(self.nkm)))
        placed += [((part, p + (0.0, over * s[1], 0.0), r, s), st) for (o, p, r, s), st in placed for part, over in STACKED.get(o, ())]
        crowd = random.Random(self.name)
        for (object_id, pos, rot, size), settings in placed:
            name = SCENERY.get(object_id)
            if name is None or object_id in mkds_movers.MOVERS or object_id in POKEY_PARTS or object_id in (POKEY_OBJECT, PIRANHA_HEAD, SNOWMAN_HEAD):
                continue
            file = f'MapObj/{name}.nsbmd'
            if object_id < STACKED_ID:
                mkds_objects.check(object_id, name)
            if file not in arc:
                missing.add(name)
                continue
            frame, pattern = None, None
            if name in SCENERY_PATTERNS and f'MapObj/{name}.nsbtp' in arc:
                pattern = nitro3d.TexturePattern(arc[f'MapObj/{name}.nsbtp'])
                setting = SCENERY_PATTERNS[name]
                frame = crowd.randrange(pattern.frames) if setting is None else settings[setting]
            if (name, frame) not in loaded:
                model = nitro3d.Model(arc[file])
                first = len(self.mats)
                tex0 = nitro3d.load_tex0(arc[file])
                tris = model.triangles(lit=True)
                flat = np.ptp([v[0][2] * MODEL_TO_WORLD for _, tri in tris for v in tri]) < FLAT_MODEL
                for m in model.mats:
                    m.tex0 = tex0
                    if flat:
                        m.polygon_attr |= 1 << 6  # both sides
                    self.mats.append(m)
                if pattern is not None:
                    mkds_movers.show_pattern_frame(model.mats, pattern, frame)
                loaded[(name, frame)] = (first, tris, flat)
            first, tris, flat = loaded[(name, frame)]
            turns = (rot[1], rot[1] + 90) if flat and name not in WALL_MODELS else (rot[1],)
            base = np.array([0.0, 0.0, 0.0])
            if name not in HANGING_MODELS and object_id < STACKED_ID:
                base[1] = -min(0.0, min(v[0][1] for _, tri in tris for v in tri)) * MODEL_TO_WORLD * size[1]
            for turn in turns:
                for mi, tri in tris:
                    vs = [(pos + base + rotate_y(np.array(v[0]) * MODEL_TO_WORLD * size, turn), v[1], v[2], v[3]) for v in tri]
                    self.triangles.append((first + mi, vs))
            # most stand outside the walls, where the course has no ground and no kart can come
            shape = mkds_objects.OBJECTS.get(object_id)
            if shape is not None and shape.shape == 'cylinder' and ground_under(pos[0], pos[2], pos[1] + OBJECT_ABOVE_GROUND, ground) is not None:
                self.kcl += pillar(pos, shape.a * size[0], shape.b * size[1])
        self.kcl += turning(floor_discs(self.nkm)) + road_edges(self.kcl, self.loops, EDGED_ROAD.get(self.name))
        self.add_bridges(arc)
        self.add_still_objects(arc)
        self.add_movers(arc)
        for name in sorted(missing):
            print(f'scenery: no model {name} in this course')

    def bake(self, arc, name, place, left_out=(), top=math.inf, mirror=False, draw=True):
        """Draw a course object's model. place: model position -> world position. left_out: its parts to
        leave off, by material; top: and all above this height of the model. mirror: x is turned over.
        -> the model's box, as (lowest corner, highest corner)."""
        if name not in self.baked:
            model = nitro3d.Model(arc[f'MapObj/{name}.nsbmd'])
            tex0 = nitro3d.load_tex0(arc[f'MapObj/{name}.nsbmd'])
            self.baked[name] = (model, len(self.mats))
            for m in model.mats:
                m.tex0 = tex0
                self.mats.append(m)
        model, first = self.baked[name]
        points = []
        for mi, tri in model.triangles(lit=True):
            if model.mats[mi].name not in left_out and max(v[0][1] * MODEL_TO_WORLD for v in tri) <= top:
                points += [np.array(v[0]) * MODEL_TO_WORLD for v in tri]
                ordered = tri[::-1] if mirror else tri  # a mirrored triangle would face away
                if draw:
                    self.triangles.append((first + mi, [(place(np.array(v[0]) * MODEL_TO_WORLD), v[1], v[2], v[3]) for v in ordered]))
        points = np.array(points)
        return points.min(0), points.max(0)

    def add_still_objects(self, arc):
        """What moves in MKDS, drawn where it is placed: see STILL_OBJECTS."""
        ground = [t for t in self.kcl if t[3][1] > 0.1]
        for (object_id, pos, rot, size), setting, path in zip(mkdsmap.placed_objects(self.nkm), mkdsmap.object_settings(self.nkm), mkdsmap.object_paths(self.nkm)):
            if object_id in HOLES and f'MapObj/{HOLES[object_id]}.nsbmd' in arc:
                found = ground_under(pos[0], pos[2], pos[1] + OBJECT_ABOVE_GROUND, ground)
                floor = np.array([pos[0], (found[0] if found else pos[1]) + HOLE_LIFT, pos[2]])
                self.bake(arc, HOLES[object_id], lambda p, floor=floor, size=size: floor + p * size)
            name, solid, lift = STILL_OBJECTS.get(object_id, FLOOR_MODELS.get(object_id) and (FLOOR_MODELS[object_id], False, 0) or (None, 0, 0))
            if name is None:
                continue
            if solid and np.linalg.norm(pos - mkdsmap.start_positions(self.nkm)[0][0]) < START_CLEAR:
                continue
            if f'MapObj/{name}.nsbmd' not in arc:
                print(f'still object: no model {name} in this course')
                continue
            if object_id == BOUND and path is not None:
                continue
            at = pos + (0.0, lift, 0.0)
            if name in GROUNDED_STILL:
                at = at + (0.0, GROUNDED_STILL[name] * size[1], 0.0)
            mirror = bool(setting) and object_id in MIRRORED_BY_SETTING
            def place(p, at=at, rot=rot, size=size, x=-1.0 if mirror else 1.0):
                return at + rotate(p * size * (x, 1.0, 1.0), rot)
            moves = object_id in mkds_movers.MOVERS
            if moves and name not in mkds_movers.SOLID_STILL:
                continue
            low, high = self.bake(arc, name, place, mirror=mirror, draw=not moves)
            if object_id in WHEELS:
                self.kcl += placed_wheel(object_id, pos, rot, size)
            elif solid:
                corners = [np.array([x, y, z]) for y in (low[1], high[1]) for x, z in ((low[0], low[2]), (high[0], low[2]), (high[0], high[2]), (low[0], high[2]))]
                self.kcl += box_walls([place(c) for c in corners])

    def add_movers(self, arc):
        """What moves in MKDS and moves here too: see mkds_movers. Left to `convert` to scale and write."""
        self.movers, self.mover_models, self.mover_patterns = [], {}, {}
        table = dict(mkds_movers.MOVERS)
        table.update({POKEY_OBJECT: POKEY_MOVER, **POKEY_PARTS})
        for (object_id, pos, rot, size), path, settings in zip(mkdsmap.placed_objects(self.nkm), mkdsmap.object_paths(self.nkm), mkdsmap.all_object_settings(self.nkm)):
            shots = FIRE_PLANT_SHOTS if object_id == FIRE_PLANT else ()
            parts = [(object_id, 0.0)] + [(part, over) for part, over in STACKED.get(object_id, ())] + [(FIRE_PLANT_SHOT, 0.0)] * (1 if shots else 0)
            table[FIRE_PLANT_SHOT] = FIRE_PLANT_MOVER
            table[PIRANHA_HEAD] = mkds_movers.FIRE_PLANT_HEAD
            table[PIRANHA_MOUTH] = mkds_movers.FIRE_PLANT_MOUTH
            table[SNOWMAN_HEAD] = SNOWMAN_HEAD_MOVER
            table[COFFIN] = COFFIN_MOVER
            under = None  # the object's own model, which its stacked parts stand where it stands
            for index, (part, over) in enumerate(parts):
                spec = table.get(part)
                if part == BURNER and path is not None:
                    spec = mkds_movers.BURNER_ON_PATH
                if part == BOUND and path is not None:
                    spec = mkds_movers.BOUND_ON_PATH
                if part == GEAR and not settings[WHITE_GEAR_SETTING]:
                    spec = spec._replace(model='gear_white')
                if spec is None:
                    continue
                if spec.model is None:
                    self.movers.append({'bullet': None, 'key': None, 'spec': spec, 'pos': pos, 'rot': rot, 'size': size, 'path': path, 'settings': settings, 'over': 0.0, 'id': part})
                    continue
                if f'MapObj/{spec.model}.nsbmd' not in arc:
                    print(f'mover: no model {spec.model} in this course')
                    continue
                if spec.kind[0] == mkds_movers.PATH and path is None:
                    continue
                mirror = bool(settings[0]) and object_id in MIRRORED_BY_SETTING
                variant = mkds_movers.pattern_variant(spec, settings, path is not None) if f'MapObj/{spec.model}.nsbtp' in arc else None
                key = (spec.model, mirror) if variant is None else (spec.model, mirror, variant)
                if part < STACKED_ID:
                    mkds_objects.check(part, spec.model)
                self.load_mover_model(arc, key)
                if spec.model == 'teresa':
                    self.load_mover_model(arc, (spec.model, mirror, 1))  # every other Boo's face
                tyres = None
                if spec.model in mkds_movers.TYRED:
                    tyre_mats, tyre_tris, axles = tyre_model(arc, spec.model)
                    tyres = ('car_tire ' + spec.model, False), axles
                    self.mover_models.setdefault(tyres[0], (tyre_mats, tyre_tris))
                bullet = None
                if spec.model == 'NsKiller1':
                    bullet = ('NsKiller2', False)
                    self.load_part_model('NsKiller2', arc)
                if part in CHAIN_CHOMPS:
                    self.load_part_model('wanwan_chain', arc)
                if part == SUN:
                    self.load_part_model(FLARE_MODEL, self.flare_arc)
                if index == 0:
                    under = key
                self.movers.append({'under': under if index else None, 'tyres': tyres, 'bullet': bullet, 'key': key, 'spec': spec, 'pos': pos + (0.0, over * size[1], 0.0), 'rot': rot, 'size': size, 'path': path, 'settings': settings, 'over': over, 'id': part,
                                    'reacts': REACTS_AS.get(part, part), 'struck': STRUCK_AS.get(part),
                                    'sway': (index, [o for _, o in parts]) if object_id == POKEY_OBJECT else None})

    def load_mover_model(self, arc, key):
        """A mover's model, by its key: (model, mirrored) and what of its texture pattern it shows
        (mkds_movers.pattern_variant): a frame of it, or TIMED, which mover_patterns then holds."""
        if key in self.mover_models:
            return
        name = key[0]
        model = nitro3d.Model(arc[f'MapObj/{name}.nsbmd'])
        tex0 = nitro3d.load_tex0(arc[f'MapObj/{name}.nsbmd'])
        for m in model.mats:
            m.tex0 = tex0
        if len(key) > 2:
            pattern = nitro3d.TexturePattern(arc[f'MapObj/{name}.nsbtp'])
            if key[2] == mkds_movers.TIMED:
                self.mover_patterns[key] = (pattern, mkds_movers.TIMED_PATTERNS.get(name))
            else:
                mkds_movers.show_pattern_frame(model.mats, pattern, key[2])
        tris = [(mi, [(tuple(np.array(v[0]) * MODEL_TO_WORLD), v[1], v[2], v[3]) for v in tri]) for mi, tri in model.triangles(lit=True)]
        if name in mkds_movers.ANIMATED:
            places, _ = mkds_movers.animate(model, nitro3d.JointAnimation(arc[f'MapObj/{name}.nsbca']))
            places = iter(places * MODEL_TO_WORLD)
            tris = [(mi, [(*v, next(places)) for v in tri]) for mi, tri in tris]
        self.mover_models[key] = (model.mats, tris)

    def load_part_model(self, name, arc):
        """A model an object brings with it: a cannon's shot, a chain's link."""
        if (name, False) not in self.mover_models:
            model = nitro3d.Model(arc[f'MapObj/{name}.nsbmd'])
            tex0 = nitro3d.load_tex0(arc[f'MapObj/{name}.nsbmd'])
            for m in model.mats:
                m.tex0 = tex0
            self.mover_models[(name, False)] = (model.mats, [(mi, [(tuple(np.array(v[0]) * MODEL_TO_WORLD), v[1], v[2], v[3]) for v in tri]) for mi, tri in model.triangles(lit=True)])

    def add_bridges(self, arc):
        """What MKDS moves to carry the road over a gap, solid and standing still. A kart rides on these,
        so each is road in the collision as well as a model."""
        for object_id, pos, rot, size in mkdsmap.placed_objects(self.nkm):
            if object_id == OPEN_BRIDGE:
                tilt = (-OPEN_BRIDGE_ANGLE, rot[1])
                self.bake(arc, 'bridge', lambda p, pos=pos, size=size: pos + rotate(p * size, tilt), OPEN_BRIDGE_LEFT_OUT, OPEN_BRIDGE_TOP)
                tip = pos + rotate(np.array([0.0, 0.0, OPEN_BRIDGE_LENGTH]), tilt)
                self.kcl += road_strip(pos, tip, OPEN_BRIDGE_WIDTH, BRIDGE_RAIL, KCL_DASH)
            elif object_id == ROTARY_BRIDGE:
                self.kcl += turning(log_road(arc, pos, rot))
            elif object_id == SLAB_OBJECT:
                self.bake(arc, 'koopa_block', lambda p, pos=pos, size=size: pos + p * size)
                half = np.array([0.0, 0.0, SLAB_HALF_DEPTH * size[2]])
                self.kcl += road_strip(pos - half, pos + half, SLAB_HALF_WIDTH * 2 * size[0])

    def picture_view(self):
        """-> the Mods screen's camera and sky. The default looks down the road from the start."""
        if self.name in PICTURE_VIEWS:
            eye, at = np.array(PICTURE_VIEWS[self.name], dtype=float)
            return eye, at, self.sky_colours()
        start, _ = mkdsmap.start_positions(self.nkm)[0]
        points = np.array([p for p, _ in self.route])
        ahead = points[(np.argmin(np.linalg.norm(points - start, axis=1)) + PICTURE_AHEAD) % len(points)]
        way = (ahead - start) * (1.0, 0.0, 1.0)
        way = way / max(np.linalg.norm(way), 1.0)
        return start - way * PICTURE_BACK + (0.0, PICTURE_UP, 0.0), ahead, self.sky_colours()

    def picture(self):
        eye, at, sky = self.picture_view()
        image = mkds_view.render(self.files, self.name, eye, at, *track_picture.RENDER, sky=sky,
                                 objects=self.name in PICTURE_VIEWS)
        return track_picture.texels(image)

    def sky_colours(self):
        """(zenith, horizon) RGB from the skybox texture's top and bottom rows; a plain blue without one."""
        if not self.sky:
            return (40, 90, 200), (150, 200, 240)
        model, tex0 = self.sky
        # a sky model can hold clouds too: the sky is the most colourful of its textures
        def colourful(m):
            a = tex0.decode(m.tex, m.pal)[..., :3].astype(float)
            return (a.max(2) - a.min(2)).mean()
        m = max(model.mats, key=colourful)
        a = tex0.decode(m.tex, m.pal)[..., :3].astype(float)
        h = a.shape[0]
        horizon = tuple(a[-h // 8:].reshape(-1, 3).mean(0))
        # a sky texture can end in black under its horizon, where a course with a sea has water
        if self.sea_colour is not None and max(horizon) < DARK_HORIZON:
            horizon = self.sea_colour
        return tuple(a[:h // 8].reshape(-1, 3).mean(0)), horizon


def main():
    ap = argparse.ArgumentParser(description='Convert a Mario Kart DS course into an installed custom track package.')
    ap.add_argument('rom', help='the player\'s own Mario Kart DS ROM (.nds)')
    ap.add_argument('course', help='course archive name under data/Course, e.g. cross_course')
    add_build_arguments(ap)
    a = ap.parse_args()
    files = nds.nitrofs(open(a.rom, 'rb').read())
    course = Course(files, a.course, a.scale)
    build(course, a, a.work or f'C:/t/mkds-{a.course}', 'mkds/' + a.course)


if __name__ == '__main__':
    main()
