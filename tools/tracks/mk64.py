"""Mario Kart 64 course data, read from the player's own ROM.

How the game lays it out is the decompilation's (github.com/n64decomp/mk64), whose names this file uses:
src/racing/memory.c (load_course: segments, vertices, packed display lists, textures), src/racing/collision.c
(generate_collision_mesh), src/racing/render_courses.c (what each course draws and collides with).

Each course has (courses/courseTable.c, CourseTable): segment 6, its course data (display lists that call
segment 7's, paths, actor spawns, track sections), MIO0-compressed; segment 9, its texture table and section
draw lists, raw; and a vertex block that holds its vertices (MIO0) and its packed display lists, which unpack
into segment 7. Segment 5 is the course's textures, each MIO0-compressed in the shared texture block.
"""
import re, struct
import numpy as np

import n64

COURSE_TABLE_ENTRY = 0x30
COURSES = 20
SEG3, SEG6, SEG7, SEG4, SEG5, SEG9, SEG13 = 3, 6, 7, 4, 5, 9, 13
# Segment 3 holds the actor textures load_actor_textures (init_actors_and_load_textures) loads: the shells' and the
# finish banner's first, a course's own from here on
COURSE_ACTOR_TEXTURES = 0x9000

# F3DEX's commands (include/PR/gbi.h with F3DEX_GBI)
G_MOVEMEM, G_VTX, G_DL, G_TRI1, G_CULLDL, G_TEXTURE, G_SETOTHERMODE_L, G_ENDDL = 0x03, 0x04, 0x06, 0xbf, 0xbe, 0xbb, 0xb9, 0xb8
G_MV_LIGHT1, G_MV_LIGHT2 = 0x86, 0x88
G_SETGEOMETRYMODE, G_CLEARGEOMETRYMODE, G_QUAD, G_TRI2 = 0xb7, 0xb6, 0xb5, 0xb1
G_SETTIMG, G_SETCOMBINE, G_SETTILE, G_LOADTILE, G_LOADBLOCK, G_SETTILESIZE, G_LOADTLUT = 0xfd, 0xfc, 0xf5, 0xf4, 0xf3, 0xf2, 0xf0
G_SETPRIMCOLOR, G_SETENVCOLOR = 0xfa, 0xfb
G_CULL_BACK, G_LIGHTING = 0x2000, 0x20000
FMT_RGBA, FMT_YUV, FMT_CI, FMT_IA, FMT_I = 0, 1, 2, 3, 4
G_TX_MIRROR, G_TX_CLAMP = 1, 2
# render mode bits (SETOTHERMODE_L's low word)
CVG_X_ALPHA, FORCE_BL, Z_UPD = 0x1000, 0x4000, 0x20

# The render modes the packed display lists set (memory.c, unpack_render_mode_*): G_RM_AA_ZB_OPA_SURF,
# G_RM_AA_ZB_TEX_EDGE, G_RM_AA_ZB_XLU_SURF, G_RM_AA_ZB_OPA_DECAL, G_RM_AA_ZB_XLU_DECAL, both cycles
RM_OPA, RM_TEX_EDGE, RM_XLU, RM_OPA_DECAL, RM_XLU_DECAL = 0x00552078, 0x00553078, 0x005049d8, 0x00552d58, 0x00504dd8


def find_course_table(rom):
    """CourseTable's place in the ROM: 20 entries whose vertices start at segment 15's start and whose textures are
    segment 9's (version-independent, as the code around it moves between releases)."""
    for o in range(0x1000, len(rom) - COURSE_TABLE_ENTRY * COURSES, 4):
        ok = True
        for i in range(COURSES):
            w = struct.unpack_from('>11I', rom, o + i * COURSE_TABLE_ENTRY)
            if not (w[6] == 0x0f000000 and w[10] >> 24 == SEG9 and w[8] >> 24 == 0x0f and 0 < w[0] < w[1] <= len(rom) and w[2] < w[3] <= len(rom)):
                ok = False
                break
        if ok:
            return o
    raise ValueError('no course table in this ROM: is it Mario Kart 64?')


def find_common_block(rom, table):
    """The common textures (segment 13, common_textures): the first MIO0 block after the course table."""
    at = rom.find(b'MIO0', table)
    if at < 0:
        raise ValueError('no common texture block')
    return at


def find_texture_base(rom, entries):
    """Where the shared block of compressed textures starts: the one place where every texture a course's table
    names begins an MIO0 block (data/other_textures in the decompilation, segment 15 in the table)."""
    starts = {m.start() for m in re.finditer(b'MIO0', rom)}
    offsets = [a & 0xffffff for a, _, _ in entries]
    for s in sorted(starts):
        base = s - offsets[0]
        if all(base + x in starts for x in offsets):
            return base
    raise ValueError('no texture block found')


# ---------------------------------------------------------------- packed display lists (memory.c, displaylist_unpack)

def unpack_displaylists(packed):
    """The packed display lists, as the F3DEX words they unpack into (segment 7), in order."""
    out = []
    p = 0

    def arg():
        nonlocal p
        p += 1
        return packed[p - 1]

    while True:
        op = arg()
        if op == 0xff:
            return out
        if op <= 0x14:  # unpack_lights
            out += [(0xbc000002, 0x80000040), (0x03860010, op * 0x18 + 0x9000008), (0x03880010, op * 0x18 + 0x9000000)]
        elif op in (0x15, 0x16, 0x17, 0x2e, 0x53):  # combine modes
            out.append((G_SETCOMBINE << 24, op))  # kept by opcode: only what is drawn with alpha matters here
        elif op in (0x18, 0x19, 0x2f, 0x54, 0x55):
            mode = {0x18: RM_OPA, 0x19: RM_TEX_EDGE, 0x2f: RM_XLU, 0x54: RM_OPA_DECAL, 0x55: RM_XLU_DECAL}[op]
            out.append(((G_SETOTHERMODE_L << 24) | (3 << 8) | 29, mode))
        elif op in (0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x2c):  # unpack_tile_sync
            width, height, fmt = {0x1a: (32, 32, 0), 0x2c: (32, 32, 0), 0x1b: (64, 32, 0), 0x1c: (32, 64, 0),
                                  0x1d: (32, 32, 3), 0x1e: (64, 32, 3), 0x1f: (32, 64, 3)}[op]
            tmem = 256 if op == 0x2c else 0
            a = arg()
            cms, masks = a & 0xf, a >> 4
            a = arg()
            cmt, maskt = a & 0xf, a >> 4
            line = (width * 2 + 7) >> 3
            out.append((0xe8000000, 0))
            out.append(((G_SETTILE << 24) | (fmt << 21) | (2 << 19) | (line << 9) | tmem, (cmt << 18) | (maskt << 14) | (cms << 8) | (masks << 4)))
            out.append((G_SETTILESIZE << 24, (((width - 1) << 2) << 12) | ((height - 1) << 2)))
        elif 0x20 <= op <= 0x25:  # unpack_tile_load_sync
            width, height, fmt = ((32, 32, 0), (64, 32, 0), (32, 64, 0), (32, 32, 3), (64, 32, 3), (32, 64, 3))[op - 0x20]
            addr = (SEG5 << 24) + (arg() << 11)
            arg()
            a = arg()
            tmem, tile = a & 0xf, a >> 4
            out.append(((G_SETTIMG << 24) | (fmt << 21) | (2 << 19), addr))
            out.append((0xe8000000, 0))
            out.append(((G_SETTILE << 24) | (fmt << 21) | (2 << 19) | tmem, tile << 24))
            out.append((0xe6000000, 0))
            out.append((G_LOADBLOCK << 24, (tile << 24) | (min(width * height - 1, 0x7ff) << 12)))
        elif op == 0x26:
            out.append(((G_TEXTURE << 24) | 1, 0xffffffff))
        elif op == 0x27:
            out.append(((G_TEXTURE << 24), 0x00010001))
        elif op == 0x28:  # unpack_vtx1
            a = arg(); b = arg()
            at = ((b << 8) | a) * 0x10
            count = arg() & 0x3f
            first = arg() & 0x3f
            out.append(((G_VTX << 24) | ((first * 2) << 16) | ((count << 10) + (16 * count - 1)), 0x04000000 + at))
        elif 0x33 <= op <= 0x52:  # unpack_vtx2
            a = arg(); b = arg()
            count = op - 0x32
            out.append(((G_VTX << 24) | ((count << 10) + (16 * count - 1)), 0x04000000 + ((b << 8) | a) * 0x10))
        elif op == 0x29:  # unpack_triangle
            a = arg(); b = arg()
            v0, v1, v2 = a & 0x1f, ((a >> 5) & 7) | ((b & 3) << 3), (b >> 2) & 0x1f
            out.append((G_TRI1 << 24, (v0 * 2 << 16) | (v1 * 2 << 8) | v2 * 2))
        elif op == 0x58:  # unpack_quadrangle: two triangles
            a = arg(); b = arg()
            v0, v1, v2 = a & 0x1f, ((a >> 5) & 7) | ((b & 3) << 3), (b >> 2) & 0x1f
            a = arg(); b = arg()
            v3, v4, v5 = a & 0x1f, ((a >> 5) & 7) | ((b & 3) << 3), (b >> 2) & 0x1f
            out.append(((G_TRI2 << 24) | (v0 * 2 << 16) | (v1 * 2 << 8) | v2 * 2, (v3 * 2 << 16) | (v4 * 2 << 8) | v5 * 2))
        elif op == 0x30:  # unpack_spline_3D: a quad
            a = arg(); b = arg(); c = arg()
            q0, q1 = a & 0x1f, ((a >> 5) & 7) | ((b & 3) << 3)
            q2, q3 = (b >> 2) & 0x1f, ((b >> 7) & 1) | ((c & 0xf) << 1)
            out.append((G_QUAD << 24, (q3 * 2 << 24) | (q0 * 2 << 16) | (q1 * 2 << 8) | q2 * 2))
        elif op == 0x2a:
            out.append((G_ENDDL << 24, 0))
        elif op == 0x2b:
            a = arg(); b = arg()
            out.append((G_DL << 24, 0x07000000 + ((b << 8) | a) * 8))
        elif op == 0x2d:
            out.append((G_CULLDL << 24, 7 * 2))
        elif op == 0x56:
            out.append((G_SETGEOMETRYMODE << 24, G_CULL_BACK))
        elif op == 0x57:
            out.append((G_CLEARGEOMETRYMODE << 24, G_CULL_BACK))
        # anything else the game skips too


# ---------------------------------------------------------------- textures

def rgba16(data):
    v = np.frombuffer(data, '>u2').astype(np.uint32)
    r, g, b = (v >> 11) & 31, (v >> 6) & 31, (v >> 1) & 31
    return np.stack([r * 255 // 31, g * 255 // 31, b * 255 // 31, (v & 1) * 255], -1).astype(np.uint8)


def decode_texture(data, fmt, siz, width, height, palette=None):
    """An N64 texture as an RGBA array (height, width, 4)."""
    n = width * height
    if fmt == FMT_RGBA and siz == 2:
        px = rgba16(data[:n * 2])
    elif fmt == FMT_RGBA and siz == 3:
        px = np.frombuffer(data[:n * 4], np.uint8).reshape(-1, 4).copy()
    elif fmt == FMT_IA and siz == 2:
        a = np.frombuffer(data[:n * 2], np.uint8).reshape(-1, 2)
        px = np.stack([a[:, 0], a[:, 0], a[:, 0], a[:, 1]], -1)
    elif fmt == FMT_IA and siz == 1:
        a = np.frombuffer(data[:n], np.uint8)
        i, al = (a >> 4) * 17, (a & 15) * 17
        px = np.stack([i, i, i, al], -1)
    elif fmt == FMT_IA and siz == 0:
        a = np.frombuffer(data[:(n + 1) // 2], np.uint8)
        nib = np.stack([a >> 4, a & 15], -1).reshape(-1)[:n]
        i, al = (nib.astype(np.uint16) >> 1) * 255 // 7, (nib & 1) * 255
        px = np.stack([i, i, i, al], -1)
    elif fmt == FMT_I and siz == 1:
        a = np.frombuffer(data[:n], np.uint8)
        px = np.stack([a, a, a, a], -1)
    elif fmt == FMT_I and siz == 0:
        a = np.frombuffer(data[:(n + 1) // 2], np.uint8)
        nib = np.stack([a >> 4, a & 15], -1).reshape(-1)[:n] * 17
        px = np.stack([nib, nib, nib, nib], -1)
    elif fmt == FMT_CI and siz == 1:
        px = palette[np.frombuffer(data[:n], np.uint8)]
    elif fmt == FMT_CI and siz == 0:
        a = np.frombuffer(data[:(n + 1) // 2], np.uint8)
        px = palette[np.stack([a >> 4, a & 15], -1).reshape(-1)[:n]]
    else:
        raise ValueError(f'texture format {fmt}/{siz}')
    return np.ascontiguousarray(px.reshape(height, width, 4).astype(np.uint8))


# ---------------------------------------------------------------- the course

class RSP:
    """What carries over from one display list to the next: the vertex buffer and the RDP's state."""
    def __init__(self, state=None):
        self.buffer = [None] * 32
        self.state = dict(state or {'geometry': G_CULL_BACK, 'mode': RM_OPA, 'tiles': {}, 'tmem': {}, 'timg': None,
                                     'texture': (0, 0xffff, 0xffff), 'tlut': None})


# Runtime vertex overrides used by course_generate_collision_mesh. A zero red
# component means preserve the original RGB (Banshee Boardwalk).
COURSE_VERTEX_COLOURS = {
    3: [((0x0878,), (0, 0, 0, 128))],
    6: [((0xADE0, 0xA540, 0x9E70, 0x0358), (255, 255, 255, 150))],
    12: [((0x1EB8,), (255, 255, 255, 180)), ((0x2308,), (255, 255, 255, 150))],
    13: [((0x2068, 0x1E18), (255, 255, 255, 150)), ((0x1318,), (255, 255, 0, 255)),
         ((0x1FB8,), (255, 255, 255, 150))],
    14: [((0x0C50, 0x0BD8, 0x0B60, 0x0AE8, 0x0CC8, 0x0D50, 0x0DD0, 0x0E48), (255, 255, 255, 100))],
    18: [((0x3FA8,), (255, 255, 255, 120))],
}


class Course:
    """One course's segments and vertices, as load_course leaves them, and its display lists to run."""

    def __init__(self, rom, course_id):
        rom = n64.big_endian(rom)
        self.rom = rom
        table = find_course_table(rom)
        w = struct.unpack_from('>11IHH', rom, table + course_id * COURSE_TABLE_ENTRY)
        dl_start, dl_end, vtx_start, vtx_end, off_start, off_end, vertex_at, vertex_count, packed_at, _final, _textures, _unknown, _ = w
        self.seg = {SEG6: n64.mio0(rom, dl_start), SEG9: rom[off_start:off_end]}
        block = rom[vtx_start:vtx_end]
        raw = n64.mio0(block, vertex_at & 0xffffff)
        self.vertices = []
        for i in range(vertex_count):
            x, y, z, s, t, c0, c1, c2, c3 = struct.unpack_from('>5h4B', raw, i * 14)
            # func_802A86A8: the low bits of the first two colours are the vertex's flag
            self.vertices.append(((x, y, z), (s, t), (c0 & 0xfc, c1 & 0xfc, c2, 0xff), (c0 & 3) | ((c1 << 2) & 0xc)))
        gfx = unpack_displaylists(block[packed_at & 0xffffff:])
        self.seg[SEG7] = b''.join(struct.pack('>II', *g) for g in gfx)
        for lists, rgba in COURSE_VERTEX_COLOURS.get(course_id, ()):
            self.set_course_vertex_colours(lists, rgba)
        # segment 5: the course's textures, decompressed one after another (decompress_textures)
        self.texture_table = []
        o = 0
        while True:
            a, c, d, _ = struct.unpack_from('>IIII', self.seg[SEG9], o)
            o += 16
            if a == 0:
                break
            self.texture_table.append((a, c, d))
        self.section_lists_at = o  # the section draw lists follow, where a course has them
        self.texture_base = find_texture_base(rom, self.texture_table)
        self.seg[SEG5] = b''.join(n64.mio0(rom, self.texture_base + (a & 0xffffff)).ljust(d, b'\0') for a, _, d in self.texture_table)
        self.seg[SEG13] = n64.mio0(rom, find_common_block(rom, table))

    def load_actor_textures(self, textures):
        """Segment 3 as init_actors_and_load_textures leaves it for this course: textures, as (offset in the shared
        texture block, size decompressed), one after another from COURSE_ACTOR_TEXTURES."""
        self.seg[SEG3] = b'\0' * COURSE_ACTOR_TEXTURES + b''.join(
            n64.mio0(self.rom, self.texture_base + offset).ljust(size, b'\0') for offset, size in textures)

    def data(self, address, size):
        seg = self.seg[address >> 24]
        o = address & 0xffffff
        return seg[o:o + size]

    def section_lists(self):
        """The segment 6 display lists segment 9 lists after its textures (<course>_dls): what the course draws."""
        out = []
        o = self.section_lists_at
        seg9 = self.seg[SEG9]
        while o + 4 <= len(seg9):
            a = n64.u32(seg9, o)
            if a >> 24 != SEG6:
                break
            out.append(a)
            o += 4
        return out

    def set_course_vertex_colours(self, lists, rgba):
        indices = set()
        for offset in lists:
            for _ in self.run((SEG7 << 24) | offset, vertex_indices=indices):
                pass
        for i in indices:
            pos, uv, colour, flag = self.vertices[i]
            self.vertices[i] = (pos, uv, (rgba[:3] if rgba[0] else colour[:3]) + rgba[3:], flag)

    def run(self, address, rsp=None, skip=(), *, vertex_indices=None):
        """Run a display list as the RSP would, and yield what it draws: (triangle as three vertices, state).
        A vertex is (position, texture coordinate, colour, flag); state is the RDP's at that moment (a dict,
        shared until it next changes). rsp: an RSP to carry on from, as a list called with G_DL does. skip: lists
        taken as empty, as nullify_displaylist leaves them."""
        rsp = rsp or RSP()
        if address in skip:
            return
        seg = address >> 24
        if seg not in self.seg:
            return
        o = address & 0xffffff
        data = self.seg[seg]
        while o + 8 <= len(data):
            w0, w1 = struct.unpack_from('>II', data, o)
            o += 8
            cmd = w0 >> 24
            state = rsp.state
            if cmd == G_ENDDL:
                return
            if cmd == G_DL:
                yield from self.run(w1, rsp, skip, vertex_indices=vertex_indices)
                if (w0 >> 16) & 0xff:  # a branch: no return
                    return
            elif cmd == G_VTX:
                count, first = (w0 >> 10) & 0x3f, ((w0 >> 16) & 0xff) >> 1
                start = (w1 & 0xffffff) // 16
                if w1 >> 24 == SEG4:
                    if vertex_indices is not None:
                        vertex_indices.update(range(start, start + count))
                    for i in range(count):
                        rsp.buffer[first + i] = self.vertices[start + i]
                else:  # a Vtx array in another segment: x, y, z, flag, s, t, r, g, b, a
                    raw = self.data(w1, count * 16)
                    for i in range(count):
                        x, y, z, f, s, t, r, g, b, a = struct.unpack_from('>4h2h4B', raw, i * 16)
                        rsp.buffer[first + i] = ((x, y, z), (s, t), (r, g, b, a), f)
            elif cmd in (G_TRI1, G_TRI2, G_QUAD):
                if cmd == G_TRI1:
                    tris = [((w1 >> 16) & 0xff, (w1 >> 8) & 0xff, w1 & 0xff)]
                elif cmd == G_TRI2:
                    tris = [((w0 >> 16) & 0xff, (w0 >> 8) & 0xff, w0 & 0xff), ((w1 >> 16) & 0xff, (w1 >> 8) & 0xff, w1 & 0xff)]
                else:
                    q = [(w1 >> 24) & 0xff, (w1 >> 16) & 0xff, (w1 >> 8) & 0xff, w1 & 0xff]
                    tris = [(q[0], q[1], q[2]), (q[0], q[2], q[3])]
                for t in tris:
                    vs = [rsp.buffer[i // 2] for i in t]
                    if None not in vs:
                        yield vs, state
            elif cmd == G_MOVEMEM and (w0 >> 16) & 0xff in (G_MV_LIGHT1, G_MV_LIGHT2):
                slot = (w0 >> 16) & 0xff
                if slot == G_MV_LIGHT1:
                    light = struct.unpack('>3B5x3b', self.data(w1, 11))
                    rsp.state = dict(state, diffuse=light[:3], light_direction=light[3:])
                else:
                    rsp.state = dict(state, ambient=tuple(self.data(w1, 3)))
            elif cmd == G_SETGEOMETRYMODE:
                rsp.state = dict(state, geometry=state['geometry'] | w1)
            elif cmd == G_CLEARGEOMETRYMODE:
                rsp.state = dict(state, geometry=state['geometry'] & ~w1)
            elif cmd == G_SETOTHERMODE_L and (w0 >> 8) & 0xff == 3:
                rsp.state = dict(state, mode=w1)
            elif cmd == G_TEXTURE:
                rsp.state = dict(state, texture=((w0 >> 8) & 7, w1 >> 16, w1 & 0xffff) if w0 & 0xff else None)
            elif cmd == G_SETTIMG:
                rsp.state = dict(state, timg=(w1, (w0 >> 21) & 7, (w0 >> 19) & 3, (w0 & 0xfff) + 1))
            elif cmd == G_SETTILE:
                tile = (w1 >> 24) & 7
                tiles = dict(state['tiles'])
                tiles[tile] = dict(tiles.get(tile, {}), fmt=(w0 >> 21) & 7, siz=(w0 >> 19) & 3, line=(w0 >> 9) & 0x1ff, tmem=w0 & 0x1ff,
                                   palette=(w1 >> 20) & 15, cmt=(w1 >> 18) & 3, maskt=(w1 >> 14) & 15, cms=(w1 >> 8) & 3, masks=(w1 >> 4) & 15)
                rsp.state = dict(state, tiles=tiles)
            elif cmd == G_SETTILESIZE:
                tile = (w1 >> 24) & 7
                tiles = dict(state['tiles'])
                tiles[tile] = dict(tiles.get(tile, {}), uls=(w0 >> 12) & 0xfff, ult=w0 & 0xfff, lrs=(w1 >> 12) & 0xfff, lrt=w1 & 0xfff)
                rsp.state = dict(state, tiles=tiles)
            elif cmd in (G_LOADBLOCK, G_LOADTILE):
                tile = state['tiles'].get((w1 >> 24) & 7, {})
                tmem = dict(state['tmem'])
                tmem[tile.get('tmem', 0)] = state['timg']
                rsp.state = dict(state, tmem=tmem)
            elif cmd == G_LOADTLUT:
                count = ((w1 >> 14) & 0x3ff) + 1
                rsp.state = dict(state, tlut=(state['timg'][0], count))

    def texture(self, state):
        """What the render tile shows: (key, RGBA array, (cms, cmt)) or None."""
        if not state.get('texture'):
            return None
        tile = state['tiles'].get(state['texture'][0], {})
        loaded = state['tmem'].get(tile.get('tmem', 0))
        if loaded is None or 'lrs' not in tile:
            return None
        addr = loaded[0]
        width = ((tile['lrs'] - tile.get('uls', 0)) >> 2) + 1
        height = ((tile['lrt'] - tile.get('ult', 0)) >> 2) + 1
        fmt, siz = tile['fmt'], tile['siz']
        palette = None
        if fmt == FMT_CI:
            pal_addr, count = state['tlut']
            palette = rgba16(self.data(pal_addr, count * 2))
            if siz == 0:
                palette = palette[tile['palette'] * 16:][:16]
        size = (width * height * (4, 8, 16, 32)[siz] + 7) // 8
        key = (addr, fmt, siz, width, height, state['tlut'][0] if palette is not None else None, tile['palette'] if palette is not None else None)
        return key, decode_texture(self.data(addr, size), fmt, siz, width, height, palette), (tile['cms'], tile['cmt']), (tile['masks'], tile['maskt'])
