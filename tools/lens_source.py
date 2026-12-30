"""Light exposed wall fragments directly from the supplied FEZ installation.

The sparse bake records masks in each wall's local (u,v) coordinates.
Take the texture, normals and per-vertex shading from the same functions as
the 3DS importer. A mesh's alpha channel controls emission, not transparency.
"""
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
import os
from pathlib import Path
import struct
import sys

from fez_content import Content
from prepare_room import rotate, trile_rotation
from lighting import Lighting
import levels
import mechanisms
import world

import lens_rows

TILE = struct.Struct("<5h256H")


def texel(texture, face, tint, fx, fy):
    # The source mesh splits the quad along the low-low to high-high diagonal.
    s = face.uv0[0] + fx * (face.uv1[0] - face.uv0[0])
    t = face.uv1[1] + fy * (face.uv0[1] - face.uv1[1])
    tx = min(texture.w - 1, max(0, int(s * texture.w + 1e-7)))
    ty = min(texture.h - 1, max(0, int(t * texture.h + 1e-7)))
    offset = 4 * (ty * texture.w + tx)
    value = 0x8000
    for channel in range(3):
        a, b, c, d = (vertex[channel] for vertex in tint)
        light = (a * (1 - max(fx, fy)) + b * max(0, fx - fy) +
                 c * min(fx, fy) + d * max(0, fy - fx))
        value |= (int(texture.pixels[offset + channel] * light / 255 + .5) >> 3) << (channel * 5)
    return value


def tiles(content, index, exporter, data, stops):
    level = content.open('levels/' + levels.NAMES[index]).level()
    tileset = content.open('trile sets/' + level.tileset).trile_set()
    layout = levels.Layout(level, tileset, rotate, trile_rotation)
    if not layout.outside or level.quantum:
        return
    mechanisms.extract(content, layout, tileset, rotate, trile_rotation)
    groups, materials, _ = world.faces(content, level, tileset, rotate, trile_rotation, layout)
    masks = lens_rows.lookup(exporter, data, levels.SCENES[index], groups, stops)
    if not masks:
        return
    lighting = Lighting(layout, tileset)
    table = defaultdict(dict)
    out = {}
    for sign, axis, depth, x, y, *bits in masks:
        side = (0 if axis == 2 else 1) + (2 if sign < 0 else 0)
        table[side, depth * sign][x, y] = bits
    for side, group in enumerate(groups):
        sign = 1 if side < 2 else -1
        axis = 0 if side & 1 else 2
        a, b = (axis + 1) % 3, (axis + 2) % 3
        normal = world.project(-side, (0, 0, 1))
        for q in group:
            lookup = table.get((side, q.z))
            if q.door or not lookup:
                continue
            lo = world.project(-side, (q.x0, q.y0, q.z))
            hi = world.project(-side, (q.x1, q.y1, q.z))
            x0, x1 = sorted((lo[a], hi[a]))
            y0, y1 = sorted((lo[b], hi[b]))
            tint = None
            for x in range(x0 >> 4, ((x1 - 1) >> 4) + 1):
                for y in range(y0 >> 4, ((y1 - 1) >> 4) + 1):
                    bits = lookup.get((x, y))
                    if bits is None:
                        continue
                    rows = range(max(0, y0 - 16*y), min(16, y1 - 16*y))
                    active = (1 << min(16, x1 - 16*x)) - (1 << max(0, x0 - 16*x))
                    if not any(bits[row] & active for row in rows):
                        continue
                    if tint is None:
                        texture = materials[q.material]
                        tint = [lighting.sample(world.project(-side, (u/16, v/16, q.z/16)), normal)
                                for u, v in ((q.x0, q.y0), (q.x1, q.y0), (q.x1, q.y1), (q.x0, q.y1))]
                    key = sign, axis, q.z * sign, x, y
                    tile = out.setdefault(key, [0] * 256)
                    for row in rows:
                        batch = bits[row] & active
                        while batch:
                            col = (batch & -batch).bit_length() - 1
                            batch &= batch - 1
                            u, v = 16*x + col + .5, 16*y + row + .5
                            right, up = (u * sign, v) if axis == 2 else (-v * sign, u)
                            fx = (right - q.x0) / (q.x1 - q.x0)
                            fy = (up - q.y0) / (q.y1 - q.y0)
                            if not (0 < fx < 1 and 0 < fy < 1):
                                raise ValueError(f'{level.name} invalid source coordinates {key}')
                            tile[row*16 + col] = texel(texture, q, tint, fx, fy)
    if len(out) != len(masks):
        raise ValueError(f'{level.name} source geometry differs from the visibility bake')
    for key in sorted(out):
        yield TILE.pack(*key, *out[key])


def start_worker(root, exporter, source, stops):
    global inputs
    inputs = Content(root.resolve()), exporter, source, stops


def bake(index):
    content, exporter, source, stops = inputs
    return b''.join(tiles(content, index, exporter, source, stops))


def export(root, dest, exporter, source, stops):
    data = bytearray()
    offsets = []
    rooms = 0
    count = len(levels.SCENES)
    # Pack in scene order, even when two workers finish in reverse order.
    workers = min(4, os.cpu_count() or 1, int(os.environ.get("FEZ_JOBS", "4")))
    with ProcessPoolExecutor(workers, initializer=start_worker,
                             initargs=(root, exporter, source, stops)) as pool:
        for i, chunk in enumerate(pool.map(bake, range(count)), 1):
            offsets.append(len(data))
            if chunk:
                rooms += 1
            data += chunk
            if i % 8 == 0 or i == count:
                print(f'First-person views {i}/{count}', flush=True)
    offsets.append(len(data))
    dest.write_bytes(b'LDS1' + struct.pack(f'<{len(offsets)}I', *offsets) + data)
    print(f'{len(data) // TILE.size} source tiles in {rooms} rooms')


if __name__ == '__main__':
    export(*map(Path, sys.argv[1:]))

