"""Find cracks in the level from a polygon dump (CTR_DEV_DUMP_FRAME, or the polys file of an F7 capture).

A crack is where the level shows something much farther away than the surfaces right around it: the sky, but
just as well the lava under Bowser's Castle or the sand under a rock. So this works on depth, not colour: the
dump's level polygons are rasterised into a depth buffer, and a pixel counts when, along a row or a column, the
nearest surface within RUN pixels on both sides is at most half as far and the two sides agree with each other.

Usage: python tools/decrypted/depth_cracks.py <polys-N.txt or folder> [--run N] [--scale S] [--png out.png]
Prints the crack pixel count (at 512x240 times --scale) per dump and a total.
"""
import argparse
import glob
import os
import sys

import numpy as np

W, H = 512, 240


def level_polys(path):
    lines = open(path).read().split('\n')
    for line in lines:
        if not line.endswith('@level'):
            continue
        t = line.split()
        n = int(t[1])
        if n not in (3, 4):
            continue
        v = [(float(t[2 + 5 * k + 2]), float(t[2 + 5 * k + 3]), float(t[2 + 5 * k + 4])) for k in range(n)]
        if any(p[2] <= 0 for p in v):
            continue  # sky and screen-space backdrops have no depth
        yield v[:3]
        if n == 4:
            yield [v[0], v[2], v[3]]  # the dump lists a quad round its edge


def rasterise(path, scale):
    w, h = W * scale, H * scale
    depth = np.full((h, w), np.inf)
    for tri in level_polys(path):
        p = np.array(tri)
        p[:, :2] *= scale
        x0, x1 = int(max(0, np.floor(p[:, 0].min()))), int(min(w - 1, np.ceil(p[:, 0].max())))
        y0, y1 = int(max(0, np.floor(p[:, 1].min()))), int(min(h - 1, np.ceil(p[:, 1].max())))
        if x0 > x1 or y0 > y1:
            continue
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = p
        d = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        if abs(d) < 1e-9:
            continue
        xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        u = ((xs - ax) * (cy - ay) - (ys - ay) * (cx - ax)) / d
        v = ((bx - ax) * (ys - ay) - (by - ay) * (xs - ax)) / d
        inside = (u >= 0) & (v >= 0) & (u + v <= 1)
        z = az + u * (bz - az) + v * (cz - az)
        block = depth[y0:y1 + 1, x0:x1 + 1]
        np.minimum(block, np.where(inside, z, np.inf), out=block)
    return depth


def cracks(depth, run):
    h, w = depth.shape
    found = np.zeros_like(depth, bool)
    for axis in (0, 1):
        d = depth if axis == 1 else depth.T
        near_l = np.full(d.shape, np.inf)
        near_r = np.full(d.shape, np.inf)
        for k in range(1, run + 1):
            near_l[:, k:] = np.minimum(near_l[:, k:], d[:, :-k])
            near_r[:, :-k] = np.minimum(near_r[:, :-k], d[:, k:])
        side = np.maximum(near_l, near_r)
        hit = (np.isfinite(side) & (d > 2 * side) & (np.maximum(near_l, near_r) < 1.5 * np.minimum(near_l, near_r)))
        found |= hit if axis == 1 else hit.T
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('path')
    ap.add_argument('--run', type=int, default=3, help='widest crack in pixels')
    ap.add_argument('--scale', type=int, default=2)
    ap.add_argument('--png')
    ap.add_argument('--ignore-bottom', type=int, default=20, help='rows of 240 at the bottom to skip: the dump leaves out what the near plane clips')
    args = ap.parse_args()
    files = sorted(glob.glob(os.path.join(args.path, '**', 'polys-*.txt'), recursive=True)) if os.path.isdir(args.path) else [args.path]
    total = 0
    for f in files:
        depth = rasterise(f, args.scale)
        mask = cracks(depth, args.run * args.scale)
        if args.ignore_bottom:
            mask[-args.ignore_bottom * args.scale:] = False
        count = int(mask.sum())
        total += count
        print(f'{os.path.relpath(f, args.path) if os.path.isdir(args.path) else os.path.basename(f)} cracks={count}')
        if args.png:
            from PIL import Image
            img = np.where(np.isfinite(depth), 255 - np.clip(depth / np.nanmax(np.where(np.isfinite(depth), depth, 0)) * 255, 0, 255), 0).astype(np.uint8)
            rgb = np.stack([img] * 3, -1)
            rgb[mask] = (255, 0, 255)
            out = args.png if len(files) == 1 else f'{os.path.splitext(args.png)[0]}-{len(files) and files.index(f)}.png'
            Image.fromarray(rgb).save(out)
    print(f'TOTAL {total}')


if __name__ == '__main__':
    sys.exit(main())
