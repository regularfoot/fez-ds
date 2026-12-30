"""Resample the two glow sprites in the local 3DS navigation atlas."""
from pathlib import Path
import struct
import sys

data = Path(sys.argv[1]).read_bytes()
magic, nv, ni = struct.unpack_from('<4sII', data)
assert magic == b'FNM9'
rects = 12 + 12 * 8
base = rects + 15 * 8 + nv * 16 + ni * 2 + 256 * 512


def spread(n):
    return (n & 1) + 2 * (n & 2) + 4 * (n & 4)


def sample(x, y):
    i = (y // 8 * 128 + x // 8) * 64 + spread(x) + 2 * spread(y)
    c, = struct.unpack_from('<H', data, base + 2 * i)
    return ((c >> 11) | ((c >> 1) & 992) | ((c << 9) & 31744)) if c & 1 else 0


with Path(sys.argv[2]).open('w') as out:
    for name, tile in [('halo', 4), ('rainbow', 5)]:
        x, y, w, h = struct.unpack_from('<4H', data, rects + 8 * tile)
        assert w == h and w % 32 == 0
        n = w // 32
        print('static constexpr uint16_t ' + name + '[1024]={', file=out)
        for j in range(32):
            row = []
            for i in range(32):
                cells = [sample(x + i*n + u, y + j*n + v) for u in range(n) for v in range(n)]
                row.append(sum(round(sum((c >> shift) & 31 for c in cells)/len(cells)) << shift
                               for shift in (0, 5, 10)))
            print(','.join(map(str, row)) + ',', file=out)
        print('};', file=out)
