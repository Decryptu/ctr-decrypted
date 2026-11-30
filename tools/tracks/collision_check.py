"""Check a converted track with the in-game collision probe (CTR_DEV_COLL_PROBE, CTR_DEV_COLL_PROBE_IN);
check_track.ps1 runs it. Exits 1 on any hole or height problem.

Every probe point stands on a ground layer of the source game's collision (MKDS's KCL, or what another
game's reader gives as one: <course>_check.json, written by the converter). For each, compare what the game found:
  hole         no ground where MKDS has ground all around (within the kart's radius)
  out of reach a hole on a hillside over OUT_OF_REACH from the route, where no kart comes
  edge         no ground, but the point is on the rim of the drivable area (wall foot, drop)
  engine edge  no ground, but a LEV ground triangle is within ENGINE_EDGE units: the engine's
               fixed-point test misses next to an edge, retail tracks too, and a kart at any speed
               crosses a gap this narrow in one frame
  height       ground found, but not on any MKDS layer within 64 units, here or 3 units away
               (a point on a wall's line can land on the top of the wall)
  wall footprint  the probe line ran down a wall face (point on the wall's base line)
and how far the drawn surface is from the ground the game found. Large gaps include their
LEV coordinates, terrain and render material so they can be checked in a fixed-camera capture.
"""
import argparse, csv, json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import levtri

parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
parser.add_argument('probe_csv')
parser.add_argument('work', help='converter work folder')
parser.add_argument('course')
parser.add_argument('--draw-gaps', help='write all large draw gaps to this CSV')
args = parser.parse_args()
probe_csv, work, course = args.probe_csv, args.work, args.course
obj_path = os.path.join(work, course + '.obj')
lev_path = os.path.join(work, 'lev', course + '_patched.lev')
# the source game's own ground, centre and route, as the converter took them (trackconv.convert)
source = json.load(open(os.path.join(work, course + '_check.json')))
centre = np.array(source['centre'])
LEV = 64 * source['scale']
ENGINE_EDGE = 3  # LEV units
PROBE_STEP = 64  # LEV units between the converter's probe points
DRAW_GAP = 16  # LEV units between the collision hit and nearest rendering
EDGE_CELL = 1024  # LEV units for the nearby quadblock lookup
OUT_OF_REACH = 440  # MKDS units from the route; the widest road is half that
route = np.array(source['route'])
KILL_PLANE = 0x200  # the steep out-of-bounds curtains MKDS hangs round a course are fall surfaces, not ground


def tri_grid(tris):
    g = {}
    for tri in tris:
        xs = [v[0] for v in tri[:3]]; zs = [v[2] for v in tri[:3]]
        for gx in range(int(min(xs) // 256), int(max(xs) // 256) + 1):
            for gz in range(int(min(zs) // 256), int(max(zs) // 256) + 1):
                g.setdefault((gx, gz), []).append(tri)
    return g


def heights(grid, x, z):
    out = []
    for a, b, c, payload in grid.get((int(x // 256), int(z // 256)), []):
        d = lambda u, v: (v[0] - u[0]) * (z - u[2]) - (v[2] - u[2]) * (x - u[0])
        s = (d(a, b), d(b, c), d(c, a))
        if min(s) >= 0 or max(s) <= 0:
            # Use the three XZ edge weights already computed for containment.
            area = sum(s)
            if abs(area) < 1e-6:
                continue
            out.append(((s[1] * a[1] + s[2] * b[1] + s[0] * c[1]) / area, payload))
    return out


# every upward-facing source collision surface is somewhere a kart can stand (road, offroad, curb tops)
layers = tri_grid([(g[0:3], g[3:6], g[6:9], g[9]) for g in source['ground']])

V = []; faces = []; cur = None
for l in open(obj_path):
    s = l.split()
    if not s: continue
    if s[0] == 'v': V.append([float(x) * 64 for x in s[1:4]])
    elif s[0] == 'usemtl': cur = s[1]
    elif s[0] == 'f' and not cur.startswith('col_'):
        poly = [V[int(x.split('/')[0]) - 1] for x in s[1:]]
        faces += [(poly[0], poly[i], poly[i + 1], cur) for i in range(1, len(poly) - 1)]
drawn_grid = tri_grid(faces)
LV, LQ = levtri.load(lev_path)
edge_quads = {}
for quad in LQ:
    _, flags, (x0, _, z0, x1, _, z1) = quad
    if flags & 0x3000:
        for cx in range(x0 // EDGE_CELL, x1 // EDGE_CELL + 1):
            for cz in range(z0 // EDGE_CELL, z1 // EDGE_CELL + 1):
                edge_quads.setdefault((cx, cz), []).append(quad)


def near_edge(x, z, y):
    for a in np.linspace(0, 2 * np.pi, 8, endpoint=False):
        px, pz = x + ENGINE_EDGE * np.cos(a), z + ENGINE_EDGE * np.sin(a)
        cell = (int(px // EDGE_CELL), int(pz // EDGE_CELL))
        if any(abs(sum(v[1] for v in tri) / 3 - y) < 0x80
               for _, _, tri in levtri.containing(LV, edge_quads.get(cell, ()), px, pz)):
            return True
    return False


counts = {'probes': 0, 'hole': 0, 'out of reach': 0, 'edge': 0, 'engine edge': 0, 'height': 0, 'wall footprint': 0}
holes = []; heights_off = []; dh_coll = []; dh_draw = []
draw_gaps = []
engine_missed = {}  # (x, z) -> y of the points the game missed within ENGINE_EDGE of a block
for r in csv.DictReader(open(probe_csv)):
    x, y, z = int(r['x']), int(r['y']), int(r['z'])
    mx, mz = x / LEV + centre[0], z / LEV + centre[2]
    ny = y / LEV + centre[1]
    here = [gy for gy, _ in heights(layers, mx, mz)]
    if not any(abs(gy - ny) < 0x80 / LEV for gy in here):
        continue  # not over MKDS ground at this height (lane probes off the road)
    counts['probes'] += 1
    gy = min(here, key=lambda g: abs(g - ny))
    if r['hit'] == '0':
        rad = 0x19 / LEV
        ring = [heights(layers, mx + rad * np.cos(a), mz + rad * np.sin(a)) for a in np.linspace(0, 2 * np.pi, 8, endpoint=False)]
        if not all(any(abs(g2 - gy) < 0x80 / LEV for g2, _ in h) for h in ring):
            counts['edge'] += 1
        elif near_edge(x, z, y):
            counts['engine edge'] += 1
            engine_missed[x, z] = y
        elif np.linalg.norm(route - (mx, ny, mz), axis=1).min() > OUT_OF_REACH:
            counts['out of reach'] += 1
        else:
            counts['hole'] += 1
            holes.append((x, y, z))
        continue
    hy = int(r['hitY'])
    near = here + [g for a in np.linspace(0, 2 * np.pi, 8, endpoint=False)
                   for g, _ in heights(layers, mx + 3 / LEV * np.cos(a), mz + 3 / LEV * np.sin(a))]
    if min(abs((g - centre[1]) * LEV - hy) for g in near) > 64:
        # the line ran down a wall face: the point is on the wall's footprint, where no
        # kart centre can be (it stays its radius away)
        if int(r['flags']) & 0x3000 == 0x2000 or int(r['flags']) & KILL_PLANE:
            counts['wall footprint'] += 1
            continue
        counts['height'] += 1
        heights_off.append((x, y, z, hy))
    dh_coll.append(hy - (gy - centre[1]) * LEV)
    drawn = heights(drawn_grid, x, z)
    if drawn and not int(r['flags']) & KILL_PLANE:  # nothing is drawn on a fall surface
        draw_y, material = min(drawn, key=lambda surface: abs(surface[0] - hy))
        gap = draw_y - hy
        dh_draw.append(gap)
        if abs(gap) > DRAW_GAP:
            draw_gaps.append((gap, x, hy, z, r['terrain'], material))

# A miss on a thin block's edge is one probe, which the kart's radius spans; a patch of them is a block the game
# does not find at all (its probe neighbours, PROBE_STEP away, all missed too): a hole
for (x, z), y in engine_missed.items():
    if all(abs(engine_missed.get((x + dx, z + dz), 1e9) - y) < 0x80 for dx, dz in ((PROBE_STEP, 0), (-PROBE_STEP, 0), (0, PROBE_STEP), (0, -PROBE_STEP))):
        counts['engine edge'] -= 1
        counts['hole'] += 1
        holes.append((x, y, z))
print(counts)
for h in holes[:20]: print('  hole at LEV', h)
for h in heights_off[:20]: print('  ground off its MKDS layer at LEV', h)
for label, differences in (('game ground - source ground', dh_coll), ('drawn surface - game ground', dh_draw)):
    if differences:
        p1, median, p99 = np.percentile(differences, [1, 50, 99])
        print(f'{label}: p1 {p1:.1f}  median {median:.1f}  p99 {p99:.1f}')
    else:
        print(f'{label}: no comparable samples')
print(f'draw gaps over {DRAW_GAP} units: {len(draw_gaps)} of {len(dh_draw)}')
for gap, x, y, z, terrain, material in sorted(draw_gaps, key=lambda point: -abs(point[0]))[:20]:
    print(f'  draw gap {gap:+.1f} at LEV ({x}, {y}, {z}), terrain {terrain}, material {material}')
if args.draw_gaps:
    with open(args.draw_gaps, 'w', newline='') as report:
        writer = csv.writer(report)
        writer.writerow(('gap', 'x', 'y', 'z', 'terrain', 'material'))
        writer.writerows(draw_gaps)
sys.exit(1 if counts['hole'] or counts['height'] else 0)
