"""Cross-check local level exports and recover a horizontal decal omitted by the side-view exporter."""
import argparse
from collections import defaultdict
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from fez_content import Content, check
import levels
import perspective
from prepare_room import make_level, rotate


def summit(content, world, dest):
    flat = [p for p in world.planes.values()
            if abs(rotate(p.rotation, (0, 0, 1))[1]) > .99]
    check(len(flat) == 1, "Unexpected village floor markings")
    p = flat[0]
    image = content.open("background planes/" + p.name).texture()
    check(p.name == "SQUARE_CIRCLES_1" and (image.w, image.h) == (16, 16)
          and p.size[:2] == (1, 1) and p.scale == (1, 1, 1)
          and rotate(p.rotation, (1, 0, 0)) == (1, 0, 0)
          and rotate(p.rotation, (0, 1, 0)) == (0, 0, -1), "Unexpected summit layout")
    dest.write_bytes(struct.pack("<3f", *p.position) + image.pixels)


def check_objects(content, level, src, map_position):
    """Compare object surfaces in the closed, resting pose on the DS grid."""
    cells = defaultdict(int)
    count, = struct.unpack("<I", src.read(4))
    for _ in range(count):
        axis, depth, a, b, *rows = struct.unpack("<4h16H", src.read(40))
        for i, mask in enumerate(rows):
            if mask:
                cells[axis, depth, a, b*16+i] |= mask

    outdoors = level.name == "VILLAGEVILLE_3D"
    hits = total = 0
    for number, obj in level.arts.items():
        label = f"{level.name} {number} {obj.name}"
        if obj.name == "treasure_mapAO":
            # The folded pickup is drawn separately from the scenery.
            check(tuple(obj.position) == map_position, label)
            continue
        mesh = content.open("art objects/" + obj.name).art().mesh
        vertices = []
        for vertex in mesh.vertices:
            local = tuple(x*s for x, s in zip(vertex, obj.scale))
            point = rotate(obj.rotation, local)
            vertices.append(tuple(round((v+p)*16) for v, p in zip(point, obj.position)))
        # Sample the central trixel of each face at its original depth.
        # The outdoor terrain merges nearby faces and culls hidden ones.
        found = 0
        for i in range(0, len(mesh.indices), 6):
            coords = list(zip(*(vertices[j] for j in mesh.indices[i:i+6])))
            d = next(k for k, axis in enumerate(coords) if min(axis) == max(axis))
            u, v = coords[(d+1) % 3], coords[(d+2) % 3]
            x, y = (min(u)+max(u))//2, (min(v)+max(v))//2
            row = cells.get((d, coords[d][0], x//16, y), 0)
            if row & (1 << (x % 16)):
                found += 1
        faces = len(mesh.indices)//6
        check(found and (outdoors or found == faces), f"{label} matched {found}/{faces} faces")
        hits += found
        total += faces
    return hits, total


def audit(content, data, dest, coverage):
    # Compare only the ten scenes used by the demo. Do not overwrite any
    # levels in DATA, which may be in use by another build of the game.
    counts = [0] * 4
    scenes = ("world", "house3d", "school", "kitchen", "abandoned_a", "abandoned_b",
              "abandoned_c", "parlor", "boiler", "geezer_house")
    with TemporaryDirectory() as tmp, coverage.open("rb") as src:
        paper = struct.unpack("<3f", src.read(12))
        folder = Path(tmp)
        with perspective.Bundle(folder / perspective.FILE) as views:
            for scene in scenes:
                name = levels.NAMES[levels.SCENES.index(scene)]
                level = content.open("levels/" + name).level()
                tiles = content.open("trile sets/" + level.tileset).trile_set()
                stats = make_level(content, folder, level, tiles, views)
                for suffix in (".bin", "-atlas.bin"):
                    path = scene + suffix
                    check((data / path).read_bytes() == (folder / path).read_bytes(),
                          "The local export differs from FEZ: " + path)
                fields = [stats[key] for key in ("triles", "props", "planes", "npcs")]
                counts = [x + y for x, y in zip(counts, fields)]
                hits, total = check_objects(content, level, src, paper)
                print(name, *fields, f"original face centres {hits}/{total}")
        check(not src.read(1), "Extra DS scenes")
        with (data / perspective.FILE).open("rb") as src:
            src.seek(8 + 12 * levels.SCENES.index("world"))
            offset, length, crc = struct.unpack("<III", src.read(12))
            start, size, digest = views.table[levels.SCENES.index("world")]
            src.seek(offset)
            check((length, crc) == (size, digest) and
                  src.read(length) == (folder / perspective.FILE).read_bytes()[start:start+size],
                  "Village horizontal mesh differs from FEZ")
        reference = folder / "summit.bin"
        summit(content, content.open("levels/villageville_3d").level(), reference)
        check(dest.read_bytes() == reference.read_bytes(), "Village summit differs from FEZ")
    print("Matched level blocks, props, planes and NPCs:", *counts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("content", type=Path)
    parser.add_argument("decal", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--coverage", type=Path)
    args = parser.parse_args()
    source = Content(args.content)
    if args.audit:
        if not args.coverage:
            parser.error("--audit needs the DS --coverage file")
        audit(source, args.audit, args.decal, args.coverage)
    else:
        summit(source, source.open("levels/villageville_3d").level(), args.decal)
