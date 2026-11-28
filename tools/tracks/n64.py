"""Minimal Nintendo 64 ROM helpers: byte order, MIO0 decompression, segmented addresses."""
import struct


def u16(b, o): return struct.unpack_from('>H', b, o)[0]
def s16(b, o): return struct.unpack_from('>h', b, o)[0]
def u32(b, o): return struct.unpack_from('>I', b, o)[0]


def big_endian(rom):
    """A ROM in the console's own byte order (.z64), from .z64, .n64 (little-endian words) or .v64 (swapped halves)."""
    magic = rom[:4]
    if magic == b'\x80\x37\x12\x40':
        return rom
    a = bytearray(rom)
    if magic == b'\x37\x80\x40\x12':  # .v64
        a[0::2], a[1::2] = rom[1::2], rom[0::2]
    elif magic == b'\x40\x12\x37\x80':  # .n64
        a[0::4], a[1::4], a[2::4], a[3::4] = rom[3::4], rom[2::4], rom[1::4], rom[0::4]
    else:
        raise ValueError('not an N64 ROM')
    return bytes(a)


def mio0(data, offset=0):
    """Decompress an MIO0 block: a bit per step (1: copy a byte, 0: copy a run from what is out already)."""
    if data[offset:offset + 4] != b'MIO0':
        raise ValueError(f'no MIO0 block at {offset:#x}')
    size, comp, raw = struct.unpack_from('>III', data, offset + 4)
    out = bytearray()
    layout, comp, raw = offset + 16, offset + comp, offset + raw
    bits, left = 0, 0
    while len(out) < size:
        if left == 0:
            bits, left = u32(data, layout), 32
            layout += 4
        if bits & 0x80000000:
            out.append(data[raw])
            raw += 1
        else:
            v = u16(data, comp)
            comp += 2
            length, back = (v >> 12) + 3, (v & 0xfff) + 1
            for _ in range(length):
                out.append(out[-back])
        bits = (bits << 1) & 0xffffffff
        left -= 1
    return bytes(out[:size])
