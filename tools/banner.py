"""Generate a local 32x32 indexed DS banner from the owner's artwork."""
from collections import Counter
from pathlib import Path
import re
import struct
import sys
import tarfile


def require(ok, source):
    if not ok:
        raise ValueError(f"Unsupported or truncated icon: {source}")


def smdh(path):
    # Raw icon.bin or the uncompressed SMDH at the end of the CIA metadata.
    with path.open("rb") as f:
        length = f.seek(0, 2)
        require(length >= 0x36C0, path)
        if length != 0x36C0:
            f.seek(20)
            require(f.read(4) == struct.pack("<I", 0x3AC0), path)
        f.seek(-0x36C0, 2)
        require(f.read(4) == b"SMDH", path)
        f.seek(-48*48*2, 2)
        pixels = struct.unpack("<2304H", f.read(48*48*2))

    def rgb(x, y):
        i = ((y >> 3)*6 + (x >> 3))*64
        for bit in range(3):
            i |= ((x >> bit & 1) | (y >> bit & 1) << 1) << (bit*2)
        p = pixels[i]
        return ((255*(p >> 11)+15)//31, (255*(p >> 5 & 63)+31)//63, (255*(p & 31)+15)//31)

    def shrink(x, y):
        samples = (rgb((3*x+i)//2, (3*y+j)//2) for i in range(3) for j in range(3))
        return tuple((sum(c)+4)//9 for c in zip(*samples))

    return [shrink(x, y) for y in range(32) for x in range(32)]


def white(r, g, b, a):
    return tuple(255-((255-c)*a+127)//255 for c in (r, g, b))


def bitmap(b):
    require(len(b) == 262282 and b[:2] == b"BM" and
            struct.unpack_from("<IIIHHI", b, 14) == (124, 256, 256, 1, 32, 3)
            and struct.unpack_from("<I", b, 10)[0] == 138, "FEZ.bmp")
    return [white(r, g, blue, a) for blue, g, r, a in struct.iter_unpack("<4B", b[138:])]


def mac_icon(b):
    # FEZ 1.12 supplies a planar PackBits-style il32 and its 8-bit mask.
    p, blocks = 8, {}
    while p < len(b):
        tag, size = struct.unpack_from(">4sI", b, p)
        require(8 <= size <= len(b)-p, "FEZ.icns")
        blocks[tag] = b[p+8:p+size]
        p += size
    data, mask = blocks.get(b"il32", b""), blocks.get(b"l8mk", b"")
    out, p = bytearray(), 0
    while p < len(data) and len(out) < 3072:
        n = data[p]
        p += 1
        if n & 128:
            out.extend(data[p:p+1]*(n-125))
            p += 1
        else:
            out.extend(data[p:p+n+1])
            p += n+1
    require(len(out) == 3072 and len(mask) == 1024 and p == len(data), "FEZ.icns")
    return [white(*c) for c in zip(out[:1024], out[1024:2048], out[2048:], mask)]


def installed(game):
    root = game.parent if game.name.lower() == "content" else game
    for path in (root/"FEZ.bmp", root/"FEZ/FEZ.bmp", root/"Content/FEZ.bmp"):
        if path.is_file():
            return bitmap(path.read_bytes()), 256
    for path in (game/"Contents/Resources/FEZ.icns", game/"Resources/FEZ.icns"):
        if path.is_file():
            return mac_icon(path.read_bytes()), 32
    if game.is_file():
        with game.open("rb") as f:
            match = re.search(rb"(?m)^arcsz=(\d+)$", f.read(8192))
            if match:
                from compression import zstd
                f.seek(-int(match[1]), 2)
                with zstd.open(f, "rb") as raw, tarfile.open(fileobj=raw, mode="r|") as archive:
                    for m in archive:
                        if m.name == "FEZ/FEZ.bmp" and m.isfile():
                            require(m.size == 262282, m.name)
                            return bitmap(archive.extractfile(m).read()), 256
    from fez_content import Content
    t = Content(game).open("other textures/reboot/hat").texture()
    require(t.w == t.h == 4, "reboot/hat")
    return [white(*c) for c in struct.iter_unpack("<4B", t.pixels)], 4


def resize(pixels, side):
    # FEZ.bmp is bottom-up. Centre the artwork on white.
    result = []
    for y in range(32):
        for x in range(32):
            if 4 <= x < 28 and 4 <= y < 28:
                u, v = ((2*n-7)*side//48 for n in (x, y))
                result.append(pixels[(255-v if side == 256 else v)*side+u])
            else:
                result.append((255, 255, 255))
    return result


def pack(image):
    # Pin white at index 1. Tile index 0 stays transparent on the DS.
    palette = [(0, 0, 0), (255, 255, 255)]
    counts = Counter(image)

    def distance(a, b):
        return sum((x-y)**2 for x, y in zip(a, b))

    def nearest(c):
        return min(range(1, len(palette)), key=lambda i: distance(c, palette[i]))

    def q5(x):
        k = (x*31+127)//255
        return k*8+(k >> 2)

    while len(palette) < 16:
        palette.append(max(counts, key=lambda c: distance(c, palette[nearest(c)])))
    for _ in range(15):
        sums = [[0]*4 for _ in palette]
        for c, n in counts.items():
            row = sums[nearest(c)]
            for j in range(3):
                row[j] += c[j]*n
            row[3] += n
        for i in range(2, 16):
            n = sums[i][3]
            if n:
                palette[i] = tuple(q5((v+n//2)//n) for v in sums[i][:3])
    table = {c: nearest(c) for c in counts}
    header = struct.pack("<2s6I2H6I", b"BM", 2102, 0, 1078, 40, 32, 32, 1, 8, 0, 1024, 0, 0, 256, 256)
    colors = b"".join(bytes((b, g, r, 0)) for r, g, b in palette)
    return header + colors.ljust(1024, b"\0") + bytes(table[image[y*32+x]] for y in reversed(range(32)) for x in range(32))


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit("usage: banner.py GAME OUTPUT.bmp [icon.bin|FEZ-Mini.cia]")
    game, dest, *source = map(Path, sys.argv[1:])
    result = pack(smdh(source[0]) if source else resize(*installed(game)))
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(result)
