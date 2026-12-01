"""Finish a CrashTeamEditor LEV for a converted track (docs/TRACK-CONVERTER.md):
- collision-only quadblocks draw nothing, and their BSP subtree is cleared from the visibility lists;
- checkpoints: nodes along the route, every ground block taking the nearest across the ground;
- bot paths: a 3-entry LevNavTable, each a NavHeader plus NavFrames (CrashTeamEditor writes none);
- the level is marked depth-tested (LEVEL_CONFIG_DEPTH_TESTED): its art was made for a depth buffer;
- and as having one texture per LOD (LEVEL_CONFIG_ONE_TEXTURE_LOD), so the extended draw distance does not
  subdivide it farther;
- every collision triangle's normal scale is recomputed from the LEV's integer vertices, and the
  triangles the grid turned away from their block get none;
- the sky colours CrashTeamEditor has no field for: the clear colour and the clear split behind the
  sky's bands;
- the item boxes and Wumpa fruit: their models, an instance for each, their hitboxes and the visible list;
- the minimap: its two icons, its entry in the spawn table and its palette in the VRM;
- the course model's texture patterns, as the level's animated textures (add_patterns)."""
import heapq
from collections import defaultdict
import numpy as np
import json, math, struct

FP_ONE_GEO = 64
OFF_CLEAR_COLOR, OFF_CONFIG_FLAGS, OFF_NUM_CHECKPOINTS, OFF_CHECKPOINTS, OFF_NAV_TABLE = 0xD8, 0xDC, 0x148, 0x14C, 0x188
OFF_NUM_FLIGHTS, OFF_FLIGHTS = 0x140, 0x144  # numSpawnType2_PosRot, game/ConvertedTrack/VehFlight.c
JUMP_PAD_HIGH = 0x20  # COLL_STEP_TRIGGER_JUMP_PAD_HIGH
FLIGHT_GATE_FROM_GROUND = 1  # SpawnPosRot.rot.x for a physical takeoff gate
QUAD_TERRAIN = 0x38
OFF_CLEAR_SPLIT = 0x160  # clearColor[0] above the horizon, [1] below: r, g, b, enable
LEVEL_CONFIG_DEPTH_TESTED = 0x80000000  # include/platform/native_gpu.h
LEVEL_CONFIG_ONE_TEXTURE_LOD = 0x40000000  # include/platform/native_draw_distance.h
LEVEL_CONFIG_MK64_GRASS_SPEED = 0x20000000  # include/namespace_Level.h
QUAD_FLAG_FAR_FACES = 0x0100  # include/namespace_Level.h
SEAM_TEXELS = 3  # faces further apart than this at a shared corner are in different repeats of a texture
SHIFT_TEXELS = 4  # a grid so uneven that one quad over its corners moves the texture this far
# The triangles COLL_FIXED_QUADBLK_GetNormVecs_HiLOD / _LoLOD build, in triNormalVecDividend order
NORMAL_TRIS = [(0, 4, 5), (4, 6, 5), (6, 4, 1), (5, 6, 2), (8, 6, 7), (7, 3, 8), (1, 7, 6), (2, 6, 8), (0, 1, 2), (1, 3, 2)]
TURNED_COS = 0.9  # fix_normals: about 25 degrees
OFF_NUM_INSTANCES, OFF_INSTANCES, OFF_NUM_MODELS, OFF_MODELS, OFF_INSTANCE_LIST = 0xC, 0x10, 0x14, 0x18, 0x24
OFF_TEX_LOOKUP, OFF_ICONS, OFF_SPAWN_TYPE1 = 0x3C, 0x40, 0x134
OFF_TEX_PATTERNS = 0x2c  # struct Level texPatterns, null in retail
QUAD_SIZE, QUAD_BBOX, QUAD_TEXTURE_LOW, QUAD_PVS = 0x5c, 0x2c, 0x40, 0x44
PVS_SIZE, PVS_INSTANCES = 0x10, 8
INSTDEF_SIZE = 0x40
LAYOUT_SIZE, LAYOUTS_PER_FACE, ABR_MASK = 12, 4, 0x60
MOVER_FLAGS = 7
CONVERTED_MOVER_ID = 0x766f4d43  # include/namespace_Instance.h
OFF_NUM_MOVER_LISTS, OFF_MOVER_LISTS = 0x138, 0x13c  # numSpawnType2, ptrSpawnType2
HITBOX_SIZE = 0x20
HITBOX_FLAG_TOUCH = 0x4c0  # BSP_HITBOX_COLLIDABLE | BSP_HITBOX_USE_Y_AXIS, class BSP_HITBOX_CLASS_TOUCH
# Each kind as retail has it: placed key, name, MODEL_ID, InstDef flags, hitbox radius, height of the
# hitbox's centre above the instance's origin
CRATE_RADIUS, CRATE_LIFT = 76, 46
KINDS = (('crates', 'crate', 8, 7, CRATE_RADIUS, CRATE_LIFT), ('fruit', 'fruit', 2, 0xf, 64, 64), ('fruit_crates', 'fruitcrate', 7, 7, CRATE_RADIUS, CRATE_LIFT))
LEAF_HITBOXES = 0x14
ICON_SIZE, ICON_LAYOUT = 0x20, 0x14
ICON_MAP_TOP, ICON_MAP_BOTTOM = 3, 4  # gGT->ptrIcons
MAP_NO_TOP_HALF = 1  # UIMapSpawnMetadata::topHalfMode: the bottom icon is the whole map
MAP_WHITE, STP = 0x7fff, 0x8000
MAP_COLOURS = 3  # transparent, edge, fill: CrashTeamEditor's palette stops there and the next word is a texel
QUAD_CHECKPOINT, NO_CHECKPOINT = 0x3e, 0xff
MAX_CHECKPOINT_NODES = 250  # a quadblock's index is 8 bits, 0xff meaning none
DIST_TO_FINISH_UNIT = 8  # LEV units; the game multiplies a node's distance by 8
SHORTEST_LAP = 34000  # LEV units; PLAYLEVEL_FINISHLINE_FAR_DISTANCE, and a margin
LEAF_REACH = 64  # a road leaf ends at the road, and a fruit's box starts above it: the kart reaches both


def _s16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def vertex_count(lev_path):
    with open(lev_path, 'rb') as f:
        data = f.read()
    return struct.unpack_from('<I', data, 4 + struct.unpack_from('<I', data, 4)[0] + 4)[0]


def game_normal_cross(a, b, c):
    """The GTE OP product COLL_FIXED_TRIANGL_GetNormVec starts from (MAC1..3)."""
    d = [_s16(c[k] - a[k]) for k in range(3)]
    e = [b[k] - a[k] for k in range(3)]
    return [d[1] * e[2] - d[2] * e[1], d[2] * e[0] - d[0] * e[2], d[0] * e[1] - d[1] * e[0]]


def game_normal_length(m, lod_shift, dividend, shift):
    n = [_s16(((x >> lod_shift) * dividend) >> shift) for x in m]
    return math.sqrt(sum(x * x for x in n)) / 4096


def exact_normal_scale(verts, tris):
    """One triNormalVecBitShift per quadblock and one dividend per triangle, so the game's fixed-point
    normal ((cross >> lodShift) * dividend >> bitShift) comes out 4096 long. CrashTeamEditor derives
    them from float positions before they are rounded to the LEV grid, and gives a triblock's four
    triangles one shared value: on slivers a few units wide that leaves normals far too short, and a
    short normal shrinks the distance the kart's sphere sweep measures, so it stops against nothing.
    Returns (shift, dividends, worst error); a too-short normal counts double, being the harmful side."""
    crosses = []
    for i, (t, lod) in enumerate(tris):
        m = game_normal_cross(*(verts[k] for k in t))
        crosses.append((i, [x >> lod for x in m], lod, m))
    best = None
    for shift in range(20):
        div = [0] * 10
        worst = 0.0
        for i, m, lod, raw in crosses:
            mag = math.sqrt(sum(x * x for x in m))
            if mag == 0:
                continue
            div[i] = max(1, min(32767, int(round(4096 * (1 << shift) / mag))))
            # a component past 16 bits wraps when the game stores it: 61440 comes out -4096, as long as
            # wanted but turned over, and the game's ground search then finds nothing on the block
            if any(abs(x * div[i]) >= 1 << 31 or not -0x8000 <= ((y >> lod) * div[i]) >> shift < 0x8000 for x, y in zip(m, raw)):
                worst = math.inf
                break
            length = game_normal_length(raw, lod, div[i], shift)
            worst = max(worst, math.inf if length == 0 else (1 / length - 1) * 2 if length < 1 else length - 1)
        if best is None or worst < best[2]:
            best = (shift, div, worst)
    return best


def _unit(m):
    length = math.sqrt(sum(x * x for x in m))
    return [x / length for x in m] if length else None


def fix_normals(data, mesh):
    """-> (worst error, quadblocks over 2%, sub-triangles given no normal), over the blocks collision
    tests (GROUND or COLLISION_SURFACE).
    A high-detail triangle turned more than TURNED_COS away from the half of the block it divides
    gets no normal (dividend 0), so the game ignores it like a zero-area one. CrashTeamEditor rounds
    a block's edge midpoints to the grid, and on a sliver a unit or two wide that stands a piece up:
    a wall that tall across the road, which stops the kart dead. Its neighbours cover the strip."""
    nq, nv, _, qoff, voff = struct.unpack_from('<5I', data, mesh)
    verts = [struct.unpack_from('<3h', data, voff + 16 * i) for i in range(nv)]
    worst = []
    ignored = 0
    for q in range(nq):
        o = qoff + 0x5c * q
        if not struct.unpack_from('<H', data, o + 0x12)[0] & 0x3000:
            continue
        idx = struct.unpack_from('<9H', data, o)
        tri = idx[2] == idx[3]  # a triblock: COLL_*_TestTriangles uses only the first four
        tris = [(tuple(idx[k] for k in t), 0) for t in NORMAL_TRIS[:8]] + [(tuple(idx[k] for k in t), 2) for t in NORMAL_TRIS[8:]]
        if tri:
            tris = tris[:4] + [((idx[0], idx[0], idx[0]), 0)] * 4 + tris[8:]
        halves = [_unit(game_normal_cross(*(verts[k] for k in tris[8 + h][0]))) for h in range(2)]
        for i in range(8):
            n = _unit(game_normal_cross(*(verts[k] for k in tris[i][0])))
            half = halves[i // 4]  # triangles 0-3 divide (0,1,2), 4-7 divide (1,3,2)
            if n and half and sum(a * b for a, b in zip(n, half)) < TURNED_COS:
                tris[i] = ((idx[0], idx[0], idx[0]), 0)
                ignored += 1
        shift, div, err = exact_normal_scale(verts, tris)
        data[o + 0x3f] = shift
        struct.pack_into('<10h', data, o + 0x48, *div)
        worst.append(err)
    return max(worst), sum(e > 0.02 for e in worst), ignored


OFF_ROUTE = 1.5  # road half widths, walked over block centres
FINISH_REACH = 3  # road half widths from the finish line's own nodes
SIDE_LANE = 0.4  # how far out of the road's half width mkds_convert puts a side lane


def rebuild_checkpoints(data, mesh, lane, side):
    """Replace CrashTeamEditor's checkpoints with nodes along the route. It walks outward from the
    start line over neighbouring blocks, so wherever two sections of a course touch through grass or
    a shared edge the walk runs round the wrong way: 4 nodes for a whole lap on Airship Fortress, and
    the game never counts a lap. Every ground block takes the node nearest it across the ground
    itself, so a wall keeps two sections of road apart, however close. Its start and end blocks
    keep their first and last nodes: the finish line runs exactly between them. Ground further from
    the route than OFF_ROUTE road widths has no checkpoint, as in retail: an infield touches two parts
    of a lap, so a node there is a quarter of a lap from the kart and the game calls that a shortcut.
    lane: the centre lane, starting at the finish line. side: a side lane, SIDE_LANE of the road's
    half width out. -> nodes' positions."""
    old = struct.unpack_from('<I', data, OFF_NUM_CHECKPOINTS)[0]
    nq, nv, _, qoff, voff = struct.unpack_from('<5I', data, mesh)
    route = [tuple(int(round(c * FP_ONE_GEO)) for c in p) for p in lane]
    stride = max(1, math.ceil(len(route) / MAX_CHECKPOINT_NODES))
    count = len(route) // stride
    along = [0.0]
    for a, b in zip(route, route[1:] + route[:1]):
        along.append(along[-1] + math.dist(a, b))
    nodes = [route[i * stride] for i in range(count)]
    width = [math.dist(lane[i * stride], side[i * stride]) * FP_ONE_GEO / SIDE_LANE for i in range(count)]
    # the game counts a lap when a kart's distance to the finish jumps past 32000, so a shorter lap counts as that long
    unit = DIST_TO_FINISH_UNIT * min(1, along[-1] / SHORTEST_LAP)
    remaining = [max(1, int((along[-1] - along[i * stride]) / unit)) for i in range(count)]

    ground = []
    centres = {}
    by_vertex = defaultdict(list)
    for q in range(nq):
        o = qoff + QUAD_SIZE * q
        if not struct.unpack_from('<H', data, o + 0x12)[0] & 0x1000:
            continue
        ground.append(q)
        idx = struct.unpack_from('<9H', data, o)
        corners = [struct.unpack_from('<3h', data, voff + 16 * i) for i in set(idx[:4])]
        centres[q] = tuple(sum(c[k] for c in corners) / len(corners) for k in range(3))
        for i in set(idx):
            by_vertex[i].append(q)
    bounds = np.array([struct.unpack_from('<6h', data, qoff + QUAD_SIZE * q + QUAD_BBOX) for q in ground])
    label = {}
    for q in ground:
        # CrashTeamEditor's walk leaves its last index on whatever it reached last too, anywhere on the
        # course: only the blocks at the finish line are the ones that keep their nodes
        index = data[qoff + QUAD_SIZE * q + QUAD_CHECKPOINT]
        node = 0 if index == 0 else count - 1 if index == old - 1 else None
        if node is not None and math.dist(centres[q], nodes[node]) < FINISH_REACH * width[node]:
            label[q] = node
    def covers(q, x, z):
        """Whether a block lies under (x, z). Its box is not enough: a long thin triangle's holds the road
        beside it, and where two parts of a lap run side by side that road would take the other's node."""
        c = [struct.unpack_from('<3h', data, voff + 16 * i) for i in struct.unpack_from('<4H', data, qoff + QUAD_SIZE * q)]
        for a, b, d in ((c[0], c[1], c[2]), (c[1], c[3], c[2])):
            side = [(v[0] - u[0]) * (z - u[2]) - (v[2] - u[2]) * (x - u[0]) for u, v in ((a, b), (b, d), (d, a))]
            if min(side) >= 0 or max(side) <= 0:
                return True
        return False
    for i, (x, y, z) in enumerate(route[:count * stride]):
        under = np.nonzero((bounds[:, 0] <= x) & (x <= bounds[:, 3]) & (bounds[:, 2] <= z) & (z <= bounds[:, 5]) &
                           (bounds[:, 1] - 64 <= y) & (y <= bounds[:, 4] + 64))[0]
        for k in under:
            if covers(ground[k], x, z):
                label.setdefault(ground[k], i // stride)
    seeded = len(label)
    heap = [(0.0, q, node) for q, node in label.items()]
    heapq.heapify(heap)
    label = {}
    walked = {}
    while heap:
        cost, q, node = heapq.heappop(heap)
        if q in label:
            continue
        label[q] = node
        walked[q] = cost
        o = qoff + QUAD_SIZE * q
        for i in set(struct.unpack_from('<9H', data, o)):
            for other in by_vertex[i]:
                if other not in label:
                    heapq.heappush(heap, (cost + math.dist(centres[q], centres[other]), other, node))
    apart = np.array(nodes, float)
    for q in ground:
        node = label.get(q)
        if node is None:  # ground the route's own ground does not reach: an island or a ledge
            node = int(((apart - centres[q]) ** 2).sum(1).argmin())
        elif walked[q] > OFF_ROUTE * width[node]:
            node = NO_CHECKPOINT
        elif walked[q] > width[node]:
            # Off the road, where a bank rises between two parts of a lap: another part may lie nearer
            # than the one the ground leads to. A node there would throw the kart forward along the lap.
            apart_q = np.hypot(apart[:, 0] - centres[q][0], apart[:, 2] - centres[q][2])
            lap_gap = np.abs(np.arange(count) - node)
            lap_gap = np.minimum(lap_gap, count - lap_gap)
            if ((apart_q < walked[q] + width[node]) & (lap_gap > count / 8)).any():
                node = NO_CHECKPOINT
        data[qoff + QUAD_SIZE * q + QUAD_CHECKPOINT] = node

    while len(data) % 4: data.append(0)
    table = len(data)
    for i, p in enumerate(nodes):
        data += struct.pack('<3hH4B', *p, remaining[i], (i + 1) % count, NO_CHECKPOINT, (i - 1) % count, NO_CHECKPOINT)
    struct.pack_into('<I', data, OFF_NUM_CHECKPOINTS, count)
    struct.pack_into('<I', data, OFF_CHECKPOINTS, table)
    return nodes, seeded


def grid_shift(p, uv, midpoints):
    """The texels one quad over a block's corners moves its texture, at the worst of its midpoints.
    p: the block's nine points. uv: its far texture's corners."""
    across = [p[1][i] - p[0][i] for i in range(3)], [p[2][i] - p[0][i] for i in range(3)]
    texels = [uv[1][i] - uv[0][i] for i in range(2)], [uv[2][i] - uv[0][i] for i in range(2)]
    worst = 0.0
    for m, a, b in midpoints:
        off = [p[m][i] - (p[a][i] + p[b][i]) / 2 for i in range(3)]
        share = [sum(x * y for x, y in zip(off, side)) / max(sum(x * x for x in side), 1) for side in across]
        worst = max(worst, *(abs(share[0] * texels[0][i] + share[1] * texels[1][i]) for i in range(2)))
    return worst


def mark_far_faces(data, nq, qoff, voff):
    """A far block is one quad textured from its outer corners, and on its way there its midpoints
    slide to the middle of its edges. Mark the blocks that cannot take that, to be drawn by face: those
    whose faces lie in different repeats of a texture, and those whose grid is uneven enough to show.
    By face costs four quads for one, so the rest stay one."""
    def layout(address):
        u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, address)
        return (clut, tpage), ((u0, v0), (u1, v1), (u2, v2), (u3, v3))
    shared = (((0, 1), (1, 0)), ((0, 3), (1, 2)), ((0, 2), (2, 0)), ((0, 3), (2, 1)),
              ((0, 3), (3, 0)), ((1, 3), (3, 1)), ((2, 3), (3, 2)))
    midpoints = ((4, 0, 1), (5, 0, 2), (6, 1, 2), (7, 1, 3), (8, 2, 3))
    marked = 0
    for q in range(nq):
        o = qoff + QUAD_SIZE * q
        flags = struct.unpack_from('<H', data, o + 0x12)[0]
        index = struct.unpack_from('<9H', data, o)
        if flags & 0x3000 or len(set(index)) != 9:
            continue
        faces = [layout(f) for f in struct.unpack_from('<4I', data, o + 0x1c)]
        p = [struct.unpack_from('<3h', data, voff + 16 * i) for i in index]
        seam = len({page for page, _ in faces}) > 1 or any(
            max(abs(a - b) for a, b in zip(faces[f][1][i], faces[g][1][j])) > SEAM_TEXELS for (f, i), (g, j) in shared)
        if seam or grid_shift(p, layout(struct.unpack_from('<I', data, o + 0x40)[0])[1], midpoints) > SHIFT_TEXELS:
            struct.pack_into('<H', data, o + 0x12, flags | QUAD_FLAG_FAR_FACES)
            marked += 1
    return marked


def add_minimap(data, pointer, block, ui_map):
    """The minimap's icons, read from where CrashTeamEditor put its image, and a one-entry spawn table
    (the game's other entries are all behind `count` checks). -> the image's palette word."""
    layout = struct.unpack_from('<I', data, block + QUAD_TEXTURE_LOW)[0]
    u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, layout)
    left, right, top, bottom = min(u0, u1, u2, u3), max(u0, u1, u2, u3), min(v0, v1, v2, v3), max(v0, v1, v2, v3)
    icons = len(data)
    for index in (ICON_MAP_TOP, ICON_MAP_BOTTOM):
        icon = bytearray(ICON_SIZE)
        icon[:16] = (f'map-{index}'.encode() + bytes(16))[:16]
        struct.pack_into('<i', icon, 0x10, index)
        struct.pack_into('<BBHBBHBBBB', icon, ICON_LAYOUT, left, top, clut, right, top, tpage, left, bottom, right, bottom)
        data += icon
    lookup = len(data)
    data += struct.pack('<4I', 2, 0, 0, 0)
    pointer(lookup + 4, icons)
    pointer(OFF_TEX_LOOKUP, lookup)
    pointer(OFF_ICONS, icons)
    metadata = len(data)
    data += struct.pack('<10h', *ui_map, MAP_NO_TOP_HALF)
    table = len(data)
    data += struct.pack('<2I', 1, 0)
    pointer(table + 4, metadata)
    pointer(OFF_SPAWN_TYPE1, table)
    return clut


def blend_map_palette(vrm, clut):
    """Retail's map palettes (bytes of a VRM -> bytes): white is drawn solid, the rest blends. A PS1
    texel blends only with its top bit set, which CrashTeamEditor does not set."""
    return blend_palette(vrm, clut, MAP_COLOURS, (0, MAP_WHITE))


def blend_palette(vrm, clut, colours, solid=(0,)):
    """Set the top bit of a palette's colours in a VRM, all but those in `solid`."""
    out = bytearray(vrm)
    cx, cy = (clut & 63) * 16, clut >> 6
    cur = 4
    while cur + 4 <= len(out):
        size = struct.unpack_from('<I', out, cur)[0]
        cur += 4
        if size == 0:
            break
        x, y, w, h = struct.unpack_from('<4h', out, cur + 0xC)
        if x <= cx and cx + colours <= x + w and y <= cy < y + h:
            for i in range(colours):
                o = cur + 0x14 + ((cy - y) * w + cx - x + i) * 2
                c = struct.unpack_from('<H', out, o)[0]
                if c & 0x7fff not in solid:
                    struct.pack_into('<H', out, o, c | STP)
            return bytes(out)
        cur += size & ~3
    raise ValueError(f'the palette {clut:#x} is not in the VRM')


def opaque_level_layouts(data, nq, qoff, blended):
    """Blend mode 3 on every level layout but those of a surface that blends: the renderer treats these as
    opaque (platform/native_gpu.c), and a level's polygon that blends costs a draw of its own."""
    layouts = set()
    for q in range(nq):
        o = qoff + QUAD_SIZE * q
        layouts.add(struct.unpack_from('<I', data, o + QUAD_TEXTURE_LOW)[0])
        for group in struct.unpack_from('<4I', data, o + 0x1c):
            if group:
                layouts.update(group + LAYOUT_SIZE * i for i in range(LAYOUTS_PER_FACE))
    for at in layouts:
        if at and struct.unpack_from('<H', data, at + 2)[0] not in blended:
            data[at + 6] |= ABR_MASK


def add_mover_lists(data, pointer, lists):
    """One list per mover (game/ConvertedTrack/Mover.c), in the level's ptrSpawnType2."""
    while len(data) % 4:
        data.append(0)
    table = len(data)
    data += bytes(8 * len(lists))
    for i, rows in enumerate(lists):
        start = len(data)
        for r in rows:
            data += struct.pack('<3h', *r)
        while len(data) % 4:
            data.append(0)
        struct.pack_into('<i', data, table + 8 * i, len(rows))
        pointer(table + 8 * i + 4, start)
    struct.pack_into('<I', data, OFF_NUM_MOVER_LISTS, len(lists))
    pointer(OFF_MOVER_LISTS, table)


def add_flights(data, pointer, flights):
    """The flights' table: a record for the gate, then one for each point of the path."""
    while len(data) % 4:
        data.append(0)
    table = len(data)
    data += bytes(8 * len(flights))
    for i, flight in enumerate(flights):
        gate_flags = FLIGHT_GATE_FROM_GROUND if flight.get('from_ground') else 0
        records = [[*flight['gate'], gate_flags, 0, 0]] + flight['points']
        start = len(data)
        for r in records:
            data += struct.pack('<6h', *r)
        while len(data) % 4:
            data.append(0)
        struct.pack_into('<i', data, table + 8 * i, len(records))
        pointer(table + 8 * i + 4, start)
    struct.pack_into('<I', data, OFF_NUM_FLIGHTS, len(flights))
    pointer(OFF_FLIGHTS, table)


def set_jump_pads(data, nq, qoff, pads):
    """Turn the trigger blocks over the jump pads' blocks into jump pads. -> how many."""
    done = 0
    for q in range(nq):
        o = qoff + QUAD_SIZE * q
        if not struct.unpack_from('<H', data, o + 0x12)[0] & 0x40:
            continue
        x0, y0, z0, x1, y1, z1 = struct.unpack_from('<6h', data, o + QUAD_BBOX)
        if any(x0 <= x <= x1 and z0 <= z <= z1 and abs(y - y0) < 128 for x, y, z in pads):
            data[o + QUAD_TERRAIN] = JUMP_PAD_HIGH
            done += 1
    return done


def find_carriers(data, nq, qoff):
    """The blocks by their bounds: a carrier block's are its key (mkds_convert, carriers)."""
    carrier_quads = {}
    for q in range(nq):
        o = qoff + QUAD_SIZE * q
        x0, y0, z0, x1, y1, z1 = struct.unpack_from('<6h', data, o + QUAD_BBOX)
        carrier_quads.setdefault((x0, y0, z0, x1, z1), o)
    return carrier_quads


def add_items(data, ptrs, items, placed, collision_leaves):
    """Append the item models, their instances and hitboxes to the LEV. -> stats."""
    def align():
        while len(data) % 4:
            data.append(0)

    mapped = set(ptrs)  # the loader refuses a slot listed twice

    def pointer(offset, target):
        struct.pack_into('<I', data, offset, target)
        if offset not in mapped:
            mapped.add(offset)
            ptrs.append(offset)

    mesh = struct.unpack_from('<I', data, 0)[0]
    nq, _, _, qoff = struct.unpack_from('<4I', data, mesh)
    carrier_quads = find_carriers(data, nq, qoff)

    if placed['flights']:
        add_flights(data, pointer, placed['flights'])
    if placed['jump_pads'] and not set_jump_pads(data, nq, qoff, placed['jump_pads']):
        raise ValueError('no trigger block over a jump pad')

    # The textures: where CrashTeamEditor put each image (only the crate has any)
    crate = items['crates']
    for group, key in zip(crate.groups, placed['carriers']):
        block = carrier_quads[tuple(key)]
        layout = struct.unpack_from('<I', data, block + QUAD_TEXTURE_LOW)[0]
        u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, layout)
        crate.retarget(group, min(u0, u1, u2, u3), min(v0, v1, v2, v3), clut, tpage)

    map_clut = add_minimap(data, pointer, carrier_quads[tuple(placed['carriers'][len(crate.groups)])], placed['map'])
    blends = []
    sizes = placed.get('blend_palette_sizes')
    for i, key in enumerate(placed['blends']):
        layout = struct.unpack_from('<I', data, carrier_quads[tuple(key)] + QUAD_TEXTURE_LOW)[0]
        clut, tpage = struct.unpack_from('<H', data, layout + 2)[0], struct.unpack_from('<H', data, layout + 6)[0]
        colours = sizes[i] if sizes is not None else 16 << 4 * ((tpage >> 7) & 1)
        blends.append((clut, colours))
    movers = items.get('movers', [])
    at_carrier = len(crate.groups) + 1
    carrier_of = {}  # the pieces of one mover's model share its images, and so their carriers
    for model in movers:
        for group in model.groups:
            if id(group['image']) not in carrier_of:
                carrier_of[id(group['image'])] = at_carrier
                at_carrier += 1
            block = carrier_quads[tuple(placed['carriers'][carrier_of[id(group['image'])]])]
            layout = struct.unpack_from('<I', data, block + QUAD_TEXTURE_LOW)[0]
            u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, layout)
            model.retarget(group, min(u0, u1, u2, u3), min(v0, v1, v2, v3), clut, tpage)

    kinds = [k for k in KINDS if k[0] != 'fruit_crates' or placed['fruit_crates']]
    if placed['fruit_crates']:
        for group in items['fruit_crates'].groups:
            block = carrier_quads[tuple(placed['carriers'][at_carrier])]
            at_carrier += 1
            layout = struct.unpack_from('<I', data, block + QUAD_TEXTURE_LOW)[0]
            u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, layout)
            items['fruit_crates'].retarget(group, min(u0, u1, u2, u3), min(v0, v1, v2, v3), clut, tpage)

    model_at = {}
    for kind, *_ in kinds:
        align()
        model_at[kind] = len(data)
        data += items[kind].blob
        for p in items[kind].pointers:
            pointer(model_at[kind] + p, struct.unpack_from('<I', items[kind].blob, p)[0] + model_at[kind])
    mover_at = []
    for model in movers:
        align()
        mover_at.append(len(data))
        data += model.blob
        for p in model.pointers:
            pointer(mover_at[-1] + p, struct.unpack_from('<I', model.blob, p)[0] + mover_at[-1])
    align()
    models = len(data)
    data += bytes(4 * (len(kinds) + len(mover_at)))
    for i, at in enumerate([model_at[k[0]] for k in kinds] + mover_at):
        pointer(models + 4 * i, at)
    pointer(OFF_MODELS, models)
    struct.pack_into('<I', data, OFF_NUM_MODELS, len(kinds) + len(mover_at))
    if placed['mover_lists']:
        add_mover_lists(data, pointer, placed['mover_lists'])

    # One InstDef per instance; a null-ended list of them for the game's pack and unpack
    placements = [(kind, i, pos) for kind, *_ in kinds for i, pos in enumerate(placed[kind])]
    by_key = {k[0]: k for k in kinds}
    align()
    defs = len(data)
    for n, (kind, i, pos) in enumerate(placements):
        _, label, model_id, flags, _, _ = by_key[kind]
        d = bytearray(INSTDEF_SIZE)
        d[:16] = (f'{label}#{i}'.encode() + bytes(16))[:16]
        struct.pack_into('<3h', d, 0x14, 4096, 4096, 4096)
        struct.pack_into('<I', d, 0x20, flags)
        struct.pack_into('<3h', d, 0x30, *pos)
        struct.pack_into('<i', d, 0x3c, model_id)
        data += d
        pointer(defs + INSTDEF_SIZE * n + 0x10, model_at[kind])
    for n, mover in enumerate(placed['movers'], len(placements)):
        d = bytearray(INSTDEF_SIZE)
        d[:16] = (f'mover#{n}'.encode() + bytes(16))[:16]
        struct.pack_into('<3h', d, 0x14, *mover['scale'])
        struct.pack_into('<I', d, 0x20, MOVER_FLAGS)
        struct.pack_into('<h', d, 0x1a, int(mover.get('drawn_only', False)))  # a piece of a big model that its first piece moves (Mover.c)
        struct.pack_into('<I', d, 0x28, mover['list'])
        struct.pack_into('<3h', d, 0x30, *mover['pos'])
        struct.pack_into('<3h', d, 0x36, *mover.get('offset', (0, 0, 0)))  # a piece of a big model: where it is from the mover's origin
        struct.pack_into('<I', d, 0x3c, CONVERTED_MOVER_ID)
        data += d
        pointer(defs + INSTDEF_SIZE * n + 0x10, model_at['crates'] if mover['model'] == 'crate' else mover_at[mover['model']])
    total = len(placements) + len(placed['movers'])
    struct.pack_into('<I', data, OFF_NUM_INSTANCES, total)
    pointer(OFF_INSTANCES, defs)

    def instance_list():
        start = len(data)
        data.extend(bytes(4 * (total + 1)))
        for i in range(total):
            pointer(start + 4 * i, defs + INSTDEF_SIZE * i)
        return start
    pointer(OFF_INSTANCE_LIST, instance_list())

    # Visibility: every instance from every block. The game flips a list between InstDefs and Instances
    # once per block that refers to it (LevInstDef_UnPack), so a shared list needs an odd count: a
    # carrier block, never stood on, takes a copy of the PVS with no list when the count is even.
    visible = instance_list()
    referring = {}
    for q in range(nq):
        p = struct.unpack_from('<I', data, qoff + QUAD_SIZE * q + QUAD_PVS)[0]
        if p:
            referring.setdefault(p, []).append(qoff + QUAD_SIZE * q)
    for pvs, blocks in referring.items():
        pointer(pvs + PVS_INSTANCES, visible)
    assert len(referring) == 1, 'one list per PVS would need one list each'
    if sum(len(b) for b in referring.values()) % 2 == 0:
        pvs = next(iter(referring))
        spare = len(data)
        source = data[pvs:pvs + PVS_SIZE]
        data += source
        for k in range(PVS_SIZE // 4):
            if pvs + 4 * k in mapped and k * 4 != PVS_INSTANCES:
                pointer(spare + 4 * k, struct.unpack_from('<I', data, pvs + 4 * k)[0])
        struct.pack_into('<I', data, spare + PVS_INSTANCES, 0)
        struct.pack_into('<I', data, carrier_quads[tuple(placed['carriers'][0])] + QUAD_PVS, spare)

    # Hitboxes: every collision leaf whose footprint the item's box overlaps lists a copy (the kart
    # search visits leaves by box, and a thin road leaf may be under only part of the item)
    hit = {}
    for n, (kind, i, pos) in enumerate(placements):
        _, label, _, _, radius, lift = by_key[kind]
        cx, cy, cz = pos[0], pos[1] + lift, pos[2]
        box = (cx - radius, cy - radius, cz - radius, cx + radius, cy + radius, cz + radius)
        found = 0
        for leaf in collision_leaves:
            x0, y0, z0, x1, y1, z1 = struct.unpack_from('<6h', data, leaf + 4)
            if x0 <= box[3] and box[0] <= x1 and z0 <= box[5] and box[2] <= z1 and y0 <= box[4] and box[1] - LEAF_REACH <= y1:
                hit.setdefault(leaf, []).append((n, box, (cx, cy, cz), radius))
                found += 1
        if not found:
            raise ValueError(f'{label} {i} at {pos} touches no collision leaf: it could not be hit')
    for leaf, entries in hit.items():
        array = len(data)
        for n, box, centre, radius in entries:
            r = bytearray(HITBOX_SIZE)
            struct.pack_into('<Hh6h3hhh', r, 0, HITBOX_FLAG_TOUCH, 0, *box, *centre, radius, radius * radius)
            data += r
            pointer(len(data) - 4, defs + INSTDEF_SIZE * n)
        data += bytes(HITBOX_SIZE)
        pointer(leaf + LEAF_HITBOXES, array)
        # The kart's search only reaches a leaf its box touches: a road leaf ends at the road, so a kart
        # in the air over an item would never see its hitbox. The leaf holds what it lists, as retail's do.
        bounds = list(struct.unpack_from('<6h', data, leaf + 4))
        for _, box, _, _ in entries:
            bounds = [min(a, b) for a, b in zip(bounds[:3], box[:3])] + [max(a, b) for a, b in zip(bounds[3:], box[3:])]
        struct.pack_into('<6h', data, leaf + 4, *bounds)
    opaque_level_layouts(data, nq, qoff, {clut for clut, _ in blends})
    return map_clut, blends, {'instances': total, 'leaves with hitboxes': len(hit), 'hitbox records': sum(len(e) for e in hit.values())}


def add_patterns(data, ptrs, carrier_quads, patterns):
    """The course model's texture patterns (mkds_convert, PATTERN_SKIP) as the level's texPatterns
    (game/ConvertedTrack/TexPattern.c): the game copies each frame's image and palette over the material's.
    A pattern's carriers say where the material's image and each frame's landed in the VRM.
    -> (blends: (clut, colours) of each frame of a pattern that blends, stats)"""
    if not patterns:
        return [], {'texture patterns': 0}
    def place(key, size):
        """A carrier's image and palette in VRAM words: (x, y, w, h), (x, y, w)."""
        layout = struct.unpack_from('<I', data, carrier_quads[tuple(key)] + QUAD_TEXTURE_LOW)[0]
        u0, v0, clut, u1, v1, tpage, u2, v2, u3, v3 = struct.unpack_from('<BBHBBHBBBB', data, layout)
        per_word = 4 if (tpage >> 7) & 3 == 0 else 2  # 4-bit texels or 8-bit
        u, v = min(u0, u1, u2, u3), min(v0, v1, v2, v3)
        if u % per_word:
            raise ValueError(f'a pattern image at texel {u} does not start on a VRAM word')
        image = ((tpage & 0xf) * 64 + u // per_word, ((tpage >> 4) & 1) * 256 + v, size[0] // per_word, size[1])
        return image, ((clut & 0x3f) * 16, clut >> 6, 16 if per_word == 4 else 256)
    while len(data) % 4: data.append(0)
    table = len(data)
    data += struct.pack('<I', len(patterns))
    blends = []
    for pattern in patterns:
        (image, clut), *frames = [place(key, pattern['size']) for key in pattern['carriers']]
        for frame_image, frame_clut in frames:
            if frame_image[2:] != image[2:] or frame_clut[2] != clut[2]:
                raise ValueError('a pattern frame is not the size or colour depth of its material\'s image')
        if pattern['blend']:
            blends += [((x // 16) | (y << 6), 16 if w == 16 else 256) for _, (x, y, w) in frames]
        data += struct.pack('<4h4h4H', *image, *clut, 1, len(pattern['frames']), pattern['skip'], len(frames), 0xffff)
        for (x, y, _, _), (cx, cy, _) in frames:
            data += struct.pack('<4H', x, y, cx, cy)
        data += bytes(k - 1 for k in pattern['frames'])
        while len(data) % 4: data.append(0)
    struct.pack_into('<I', data, OFF_TEX_PATTERNS, table)
    if OFF_TEX_PATTERNS not in ptrs:
        ptrs.append(OFF_TEX_PATTERNS)
    return blends, {'texture patterns': len(patterns), 'their bytes': len(data) - table}


def patch(lev_path, vrm_path, nav_path, out_path, out_vrm, zenith, horizon, items, placed, below=None, extra_flags=0):
    lev = open(lev_path, 'rb').read()
    data_len = struct.unpack_from('<I', lev, 0)[0]
    data = bytearray(lev[4:4 + data_len])
    nptr = struct.unpack_from('<I', lev, 4 + data_len)[0] // 4
    ptrs = list(struct.unpack_from(f'<{nptr}I', lev, 8 + data_len))
    tail = lev[8 + data_len + 4 * nptr:]
    assert not tail, 'unexpected bytes after the pointer map'

    # Collision blocks (the converter draws nothing but the render mesh, which has no collision
    # flags): retail hides a face by its draw mode
    # (2 bits per face at drawOrderLow bit 8 + 5*face + 3; 3 draws nothing).
    # CrashTeamEditor writes every face as drawn.
    mesh = struct.unpack_from('<I', data, 0)[0]
    nq, _, _, qoff, voff = struct.unpack_from('<5I', data, mesh)
    normal_error, normal_bad, normal_ignored = fix_normals(data, mesh)
    hidden = 0
    for q in range(nq):
        o = qoff + 0x5c * q
        if not struct.unpack_from('<H', data, o + 0x12)[0] & 0x3000:
            # CTE gives a material whose image it refused an all-zero layout: the block would sample
            # the framebuffer at VRAM (0, 0)
            faces = struct.unpack_from('<4I', data, o + 0x1c)
            assert all(any(data[t:t + 12]) for t in faces), f'drawn block {q} has no texture'
        if struct.unpack_from('<H', data, o + 0x12)[0] & 0x3000:  # GROUND or COLLISION_SURFACE: collision-only blocks
            dl = struct.unpack_from('<I', data, o + 0x14)[0]
            for face in range(4):
                dl |= 3 << (8 + 5 * face + 3)
            struct.pack_into('<I', data, o + 0x14, dl)
            hidden += 1

    # The BSP keeps collision-only blocks in their own subtree (cte bsp.cpp root split): clear
    # every node of it in every visibility list, so the renderer never walks those blocks. The
    # game reads bit 31 - (id & 31) of word id >> 5 (RenderLists_IsVisible).
    bsp, nbsp = struct.unpack_from('<2I', data, mesh + 0x18)
    nodes = [struct.unpack_from('<HH', data, bsp + 0x20 * i) for i in range(nbsp)]
    assert all(nid == i for i, (_, nid) in enumerate(nodes)), 'BSP node ids are not array indexes'
    collision_only = {}
    def only_collision(i):
        flag = nodes[i][0]
        o = bsp + 0x20 * i
        if flag & 1:
            n, qp = struct.unpack_from('<iI', data, o + 0x18)
            ok = all(struct.unpack_from('<H', data, qp + 0x5c * k + 0x12)[0] & 0x3000 for k in range(n))
        else:
            ok = True
            for c in struct.unpack_from('<2H', data, o + 0x18):
                if c != 0xffff:
                    ok = only_collision(c & 0x3fff) and ok
        collision_only[i] = ok
        return ok
    only_collision(0)
    vis_lists = set()
    for q in range(nq):
        pvs = struct.unpack_from('<I', data, qoff + 0x5c * q + 0x44)[0]
        if pvs:
            vis_lists.add(struct.unpack_from('<I', data, pvs)[0])
    culled = [i for i, ok in collision_only.items() if ok and i != 0]
    for vl in vis_lists:
        for i in culled:
            o = vl + 4 * (i >> 5)
            struct.pack_into('<I', data, o, struct.unpack_from('<I', data, o)[0] & ~(1 << (31 - (i & 31))))

    collision_leaves = [bsp + 0x20 * i for i, ok in collision_only.items() if ok and nodes[i][0] & 1]
    map_clut, blends, item_stats = add_items(data, ptrs, items, placed, collision_leaves)

    def refit(i):
        """A branch's box holds its children's, which add_items grew. -> the node's box"""
        o = bsp + 0x20 * i
        box = list(struct.unpack_from('<6h', data, o + 4))
        if nodes[i][0] & 1:
            return box
        for c in struct.unpack_from('<2H', data, o + 0x18):
            if c != 0xffff:
                child = refit(c & 0x3fff)
                box = [min(a, b) for a, b in zip(box[:3], child[:3])] + [max(a, b) for a, b in zip(box[3:], child[3:])]
        struct.pack_into('<6h', data, o + 4, *box)
        return box
    refit(0)

    nav = json.load(open(nav_path))
    lanes = nav['lanes']
    cps, seeded_blocks = rebuild_checkpoints(data, mesh, lanes[0], lanes[1])
    ncp = len(cps)
    while len(data) % 4: data.append(0)
    table = len(data)
    data += bytes(12)
    for lane_i, lane in enumerate(lanes[:3]):
        pos = [tuple(int(round(c * FP_ONE_GEO)) for c in p) for p in lane]
        n = len(pos)
        head = len(data)
        struct.pack_into('<I', data, table + 4 * lane_i, head)
        ptrs.append(table + 4 * lane_i)
        hdr = bytearray(0x4c)
        struct.pack_into('<hhi', hdr, 0, -0x1303, n, pos[0][1])
        data += hdr
        for i in range(n + 1):  # the engine reads one frame past the last (BOTS 'last'); repeat the first
            p, q = pos[i % n], pos[(i + 1) % n]
            dx, dy, dz = q[0] - p[0], q[1] - p[1], q[2] - p[2]
            yaw = int(round(math.atan2(dx, dz) * 4096 / (2 * math.pi))) & 0xfff
            near = min(range(ncp), key=lambda c: sum((cps[c][k] - p[k]) ** 2 for k in range(3)))
            fr = bytearray(0x14)
            struct.pack_into('<3h', fr, 0, *p)
            fr[7] = yaw >> 4
            struct.pack_into('<hhhhBB', fr, 0x0a, min(int(math.sqrt(dx*dx+dy*dy+dz*dz)), 32767),
                             min(int(math.sqrt(dx*dx+dz*dz)), 32767), nav['flags'][lane_i][i % n], 0x7fff, near, 0)
            data += fr
    struct.pack_into('<I', data, OFF_NAV_TABLE, table)
    # MKDS draws with a depth buffer: billboards, fences and signs hang a few units in front of the
    # walls they are on, which the per-block ordering table sort swaps as the camera moves. And
    # CrashTeamEditor writes one layout to all four LOD slots of a texture group.
    far_faces = mark_far_faces(data, nq, qoff, voff)
    pattern_blends, pattern_stats = add_patterns(data, ptrs, find_carriers(data, nq, qoff), placed.get('patterns', []))
    blends += pattern_blends
    struct.pack_into('<I', data, OFF_CONFIG_FLAGS,
                     struct.unpack_from('<I', data, OFF_CONFIG_FLAGS)[0] |
                     LEVEL_CONFIG_DEPTH_TESTED | LEVEL_CONFIG_ONE_TEXTURE_LOD | extra_flags)
    # CrashTeamEditor reads the clear colour from a LEV but never writes it: without this the backdrop is black
    data[OFF_CLEAR_COLOR:OFF_CLEAR_COLOR + 4] = bytes(round(c) for c in horizon) + b'\0'
    # The clear split above and below the horizon, as retail levels set it (the bands blend across it)
    data[OFF_CLEAR_SPLIT:OFF_CLEAR_SPLIT + 8] = b''.join(bytes(round(c) for c in rgb) + b'\1' for rgb in (zenith, below or horizon))
    out = struct.pack('<I', len(data)) + bytes(data) + struct.pack('<I', 4 * len(ptrs)) + struct.pack(f'<{len(ptrs)}I', *ptrs)
    open(out_path, 'wb').write(out)
    vram = blend_map_palette(open(vrm_path, 'rb').read(), map_clut)
    for clut, colours in blends:
        vram = blend_palette(vram, clut, colours)
    open(out_vrm, 'wb').write(vram)
    return {'lanes': len(lanes), 'far blocks drawn by face': far_faces, 'checkpoints': ncp, 'blocks under the route': seeded_blocks, 'hidden quadblocks': hidden,
            'culled bsp nodes': len(culled), 'of': nbsp, 'vis lists': len(vis_lists),
            'worst collision normal error': round(normal_error, 4), 'quadblocks over 2%': normal_bad,
            'collision triangles turned by the grid, ignored': normal_ignored, **item_stats, **pattern_stats}
