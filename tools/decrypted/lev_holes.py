"""Holes in a LEV's drawn mesh, measured in the world rather than on screen.

Every edge of a drawn triangle that no other drawn triangle shares is checked: a point PROBE units past the edge,
in the triangle's own plane, must lie within COVER units of some other drawn triangle. If nothing is there, what
lies behind the course shows through, whether that is sky, lava or the sand a few units below; a screen-depth test
misses the last kind. Edges on the course's outer rim count too, so compare totals between two builds of the same
course rather than reading one alone.

usage: lev_holes.py <lev> [<lev> ...] [--list N]"""
import argparse
import os
import sys
from collections import Counter, defaultdict

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tracks'))
import levtri  # noqa: E402

PROBE, COVER, CELL, MIN_EDGE, NEAR, ACROSS = 4.0, 3.0, 64.0, 4.0, 256, 160.0


def point_triangle_distance(p, a, b, c):
    """Distance from p to triangle abc (Ericson, Real-Time Collision Detection 5.1.5)."""
    ab, ac, ap = b - a, c - a, p - a
    d1, d2 = ab @ ap, ac @ ap
    if d1 <= 0 and d2 <= 0:
        return np.linalg.norm(ap)
    bp = p - b
    d3, d4 = ab @ bp, ac @ bp
    if d3 >= 0 and d4 <= d3:
        return np.linalg.norm(bp)
    vc = d1 * d4 - d3 * d2
    if vc <= 0 and d1 >= 0 and d3 <= 0:
        return np.linalg.norm(p - (a + ab * (d1 / (d1 - d3))))
    cp = p - c
    d5, d6 = ab @ cp, ac @ cp
    if d6 >= 0 and d5 <= d6:
        return np.linalg.norm(cp)
    vb = d5 * d2 - d1 * d6
    if vb <= 0 and d2 >= 0 and d6 <= 0:
        return np.linalg.norm(p - (a + ac * (d2 / (d2 - d6))))
    va = d3 * d6 - d5 * d4
    if va <= 0 and d4 - d3 >= 0 and d5 - d6 >= 0:
        return np.linalg.norm(p - (b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)))))
    denom = 1 / (va + vb + vc)
    return np.linalg.norm(p - (a + ab * (vb * denom) + ac * (vc * denom)))


def segment_crosses(p, q, a, b, c):
    """Whether segment pq passes through triangle abc: an edge tucked through another face (a road's edge pushed
    into the wall beside it) is covered by that face."""
    d = q - p
    e1, e2 = b - a, c - a
    h = np.cross(d, e2)
    det = e1 @ h
    if abs(det) < 1e-9:
        return False
    s = p - a
    u = (s @ h) / det
    if u < 0 or u > 1:
        return False
    w = np.cross(s, e1)
    v = (d @ w) / det
    if v < 0 or u + v > 1:
        return False
    t = (e2 @ w) / det
    return 0 <= t <= 1


def holes(path):
    vertices, quads = levtri.load(path)
    vertices = np.array(vertices, float)
    # only where a kart can be: drivable ground (not a rescue plane) within NEAR, so the course's outer rim and
    # far scenery do not drown the count
    drivable = set()
    for idx, flags, _bb in quads:
        if flags & 0x1000 and not flags & 0x200:
            for p in vertices[list(idx)]:
                drivable.add((int(p[0] // NEAR), int(p[2] // NEAR)))
    tris = []
    for idx, _flags, _bb in quads:
        for t in (levtri.TRIS if idx[2] != idx[3] else levtri.TRIS[:4]):
            tri = vertices[[idx[i] for i in t]]
            if np.linalg.norm(np.cross(tri[1] - tri[0], tri[2] - tri[0])) > 1e-6:
                tris.append(tri)
    grid = defaultdict(list)
    for k, tri in enumerate(tris):
        low, high = np.floor(tri.min(0) / CELL).astype(int), np.floor(tri.max(0) / CELL).astype(int)
        for x in range(low[0], high[0] + 1):
            for y in range(low[1], high[1] + 1):
                for z in range(low[2], high[2] + 1):
                    grid[x, y, z].append(k)
    uses = Counter()
    owner = {}
    for k, tri in enumerate(tris):
        for i in range(3):
            edge = tuple(sorted((tuple(tri[i]), tuple(tri[(i + 1) % 3]))))
            uses[edge] += 1
            owner[edge] = k
    found = []
    for edge, n in uses.items():
        if n != 1:
            continue
        a, b = np.array(edge)
        length = np.linalg.norm(b - a)
        if length < MIN_EDGE:
            continue
        mid = (a + b) / 2
        gx, gz = int(mid[0] // NEAR), int(mid[2] // NEAR)
        if not any((gx + dx, gz + dz) in drivable for dx in (-1, 0, 1) for dz in (-1, 0, 1)):
            continue
        tri = tris[owner[edge]]
        normal = np.cross(tri[1] - tri[0], tri[2] - tri[0])
        out = np.cross(b - a, normal)
        out /= np.linalg.norm(out)
        if out @ ((a + b) / 2 - tri.mean(0)) < 0:
            out = -out
        p = (a + b) / 2 + out * PROBE
        cell = np.floor(p / CELL).astype(int)
        near = {k for dx in (-1, 0, 1) for dy in (-1, 0, 1) for dz in (-1, 0, 1)
                for k in grid.get((cell[0] + dx, cell[1] + dy, cell[2] + dz), ())}
        start = (a + b) / 2 - out * PROBE
        if not any(k != owner[edge] and (point_triangle_distance(p, *tris[k]) <= COVER
                                         or segment_crosses(start, p, *tris[k])) for k in near):
            found.append((length, a, b, out))
    # A hole has a rim on both sides: keep an uncovered edge only when another uncovered edge faces it across at
    # most ACROSS units. An edge with nothing facing it is the course's skyline (a cliff top, a wall's crest).
    cells = defaultdict(list)
    for i, (_, a, b, _) in enumerate(found):
        cells[tuple(np.floor((a + b) / 2 / ACROSS).astype(int))].append(i)
    holes_found = []
    for i, (length, a, b, out) in enumerate(found):
        mid = (a + b) / 2
        along = (b - a) / length
        c = np.floor(mid / ACROSS).astype(int)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for j in cells.get((c[0] + dx, c[1] + dy, c[2] + dz), ()):
                        if j == i:
                            continue
                        _, oa, ob, oout = found[j]
                        other = (oa + ob) / 2 - mid
                        ahead = other @ out
                        side = np.linalg.norm(other - out * ahead - along * (other @ along))
                        if 0 < ahead <= ACROSS and side <= ACROSS / 2 and oout @ out < -0.5:
                            holes_found.append((length, mid, a, b))
                            break
                    else:
                        continue
                    break
                else:
                    continue
                break
    return holes_found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('levs', nargs='+')
    ap.add_argument('--list', type=int, default=0, help='print the N longest hole edges')
    a = ap.parse_args()
    for path in a.levs:
        found = holes(path)
        print(f'{path}: {len(found)} hole edges, {sum(f[0] for f in found):.0f} LEV units')
        for length, mid, ea, eb in sorted(found, key=lambda f: -f[0])[:a.list]:
            print(f'  {length:6.0f} at {mid.round().astype(int).tolist()}: {ea.round().astype(int).tolist()} to {eb.round().astype(int).tolist()}')


if __name__ == '__main__':
    main()
