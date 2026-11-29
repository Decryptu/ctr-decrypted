"""Convert a Mario Kart 64 course from the player's own ROM into an installed custom track package.

  python tools/tracks/mk64_convert.py <rom.z64> mario_raceway --title "Mario Raceway" --disc <ctr-u.bin>

mk64.py reads the ROM; this file turns a course into what trackconv.build takes (docs/TRACK-SOURCES.md):
what the game draws, its collision with each surface as the KCL type that means the same, the CPU path as
the route, and the item boxes. Per-course facts (which display lists are drawn and how, which collide, the
height under which Lakitu comes) are the game's own, from src/racing/render_courses.c in the decompilation.
"""
import argparse, math, os, struct, sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mk64, n64, mkds_view, track_picture
from trackconv import *  # noqa: F403

# The four MK64 courses MKDS remade run 1.36 to 1.69 times longer laps there (1.53 on average): an MK64 unit is
# this many MKDS world units, the converter's own (trackconv), so a course has the size MKDS gives a kart course.
MK64_TO_WORLD = 1.5

# SURFACE_TYPE (include/mk64.h) of a floor -> its KCL type. The rear tyres' drag (kart_attributes.c, D_800E28B0)
# is 0 on road, about 0.3 on the dirt, sand and snow a course runs on, which MKDS's remakes made plain road, 0.28
# on snow beside the road and 0.58 on what lies off it.
ROAD, OFF_ROAD, WEAK_OFF_ROAD, WALL, FALL, BOOST_RAMP = 0x00, 0x03, 0x02, 0x08, 0x0a, 0x12
SURFACES = {
    0x01: ROAD, 0x02: ROAD, 0x03: ROAD, 0x04: ROAD, 0x05: ROAD, 0x06: ROAD, 0x07: OFF_ROAD, 0x08: OFF_ROAD,
    0x09: ROAD, 0x0a: OFF_ROAD, 0x0b: WEAK_OFF_ROAD, 0x0c: ROAD, 0x0d: OFF_ROAD, 0x0e: ROAD, 0x0f: ROAD,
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
    def __init__(self, cid, title, path, boxes, sections, lists, draw=(), collide=(), fall=None, sky=None, skip=(), foliage=None, scale=None, dry=None):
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


class Foliage:
    """A course's trees, bushes or cacti (spawn_foliage): its spawn list in segment 6, the textures it loads into
    segment 3 (as offsets in the shared texture block and their sizes), and by a spawn's id (None: any) the display
    list its actor draws, the palette loaded before it in segment 13 (or None) and the actor's trunk: radius and height."""
    def __init__(self, spawns, count, textures, kinds):
        self.spawns, self.count, self.textures, self.kinds = spawns, count, textures, kinds


TREE_TLUT = 0x0d004c68  # common_tlut_trees_import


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
                         foliage=Foliage(0x9570, 28, [(0x4f45c, 0x800)], {None: (0x06006a68, TREE_TLUT, 3, 20)})),
    'choco_mountain': Spec(1, 'Choco Mountain', 0x47f0, (0x7250, 16), (0x72d0, 71), [(S9, 0x150, 96, OPA, False, 0)],
                           draw=[(0x07005a70, OPA, False), (0x07000828, OPA, False), (0x070008e0, OPA, False), (0x07005868, OPA, False),
                                 (0x07000448, EDGE, True), (0x070005d8, EDGE, True), (0x07000718, EDGE, False)],
                           fall=-80, sky=sky(255, 255, 255, 255, 255, 255),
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
                               fall=-20, sky=sky(48, 1688, 54136, 216, 7144, 32248)),
    'royal_raceway': Spec(7, 'Royal Raceway', 0xb828, (0xdb80, 21), (0xdc28, 119), [(S9, 0x2c0, 132, OPA, False, 0)],
                          draw=[(0x0700a648, OPA, False), (0x070011a8, OPA, False), (0x070008a0, EDGE, True)],
                          fall=-60, sky=sky(238, 144, 255, 255, 224, 240),
                         foliage=Foliage(0xda78, 33, [(0x4fb3c, 0x800), (0x50d50, 0x800)], {6: (0x0600d578, TREE_TLUT, 3, 17), 7: (0x0600d4a0, TREE_TLUT, 3, 17)})),
    'luigi_raceway': Spec(8, 'Luigi Raceway', 0xa6d0, (0xfde8, 19), (0xff28, 113), [(S9, 0x290, 120, OPA, False, 0)],
                          draw=[(0x070000e0, EDGE, False), (0x07000068, EDGE, False)], sky=sky(128, 4280, 6136, 216, 7144, 32248),
                         foliage=Foliage(0xfe80, 21, [(0x50468, 0x800), (0x50678, 0x800)], {None: (0x0600fc70, TREE_TLUT, 3, 17)})),
    'moo_moo_farm': Spec(9, 'Moo Moo Farm', 0xede8, (0x143e0, 27), (0x144b8, 77), [(S9, 0x1d0, 92, OPA, False, 0)],
                         draw=[(0x07004df8, OPA, False), (0x07005640, OPA, False), (0x07005410, OPA, False), (0x06013ff8, OPA, False),
                               (0x06014060, OPA, False), (0x070010c0, EDGE, False)],
                         sky=sky(0, 18, 255, 197, 211, 255),
                         foliage=Foliage(0x14330, 22, [(0x4fe28, 0x800), (0x50118, 0x800)], {None: (0x06013f20, TREE_TLUT, 3, 17)})),
    'toads_turnpike': Spec(10, "Toad's Turnpike", 0x3d30, (0x23ae0, 17), (0x23b68, 23), [(S6, 0x239a0, 80, OPA, False, 0)],
                           draw=[(0x07000000, EDGE, False), (0x07000068, EDGE, False), (0x070000d8, EDGE, False)],
                           sky=sky(0, 2, 94, 209, 65, 23)),
    'kalimari_desert': Spec(11, 'Kalimari Desert', 0x6ec0, (0x22e88, 16), (0x23070, 102), [(S9, 0x1a0, 80, OPA, False, 0)],
                            draw=[(0x07001ed8, OPA, False), (0x07001b18, OPA, False), (0x07008330, OPA, False),
                                  (0x07000998, EDGE, True), (0x07000270, EDGE, True)],
                            sky=sky(195, 231, 255, 255, 192, 0),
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
                               fall=-475, sky=sky(255, 174, 0, 255, 229, 124)),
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
        self.sea_colour = self.below_horizon = self.shortcut_opening = None
        self.wall_models = set()
        self.credit = 'Nintendo, converted by Decrypt'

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
