"""Find covered top-only contacts on the original, unprojected trile grid.

The room exporter merges non-supporting tiles at the same screen position.
Some are therefore missing even in a full scan of a projected column.
Only the host packer needs this table. It never goes into either DS binary.
"""
from functools import lru_cache
from pathlib import Path
import sys

from fez_content import Content
from levels import NAMES
from prepare_room import rotate, trile_rotation
from world import normal, project


@lru_cache(None)
def face(side, phi):
    return normal(side, trile_rotation(phi), rotate)


def sealed(arts, side, at):
    """Cover only a complete cell backed by the flush face of a fixed prop.

    The exported doorway mesh replaces masonry. Its back can be made
    from several quads, including the two half-width ends of a lintel.
    A bounding box alone would also block openings and playable rims.
    """
    x, y, depth = project(side, at)
    spans = []
    for points, indices in arts:
        vertices = [project(side, p) for p in points]
        if min(v[2] for v in vertices) != depth + .5:
            continue
        for i in range(0, len(indices)-5, 6):
            a, b, c, d, e, f = (vertices[j] for j in indices[i:i+6])
            corners = {a, b, c, d, e, f}
            if len(corners) != 4 or any(p[2] != depth + .5 for p in corners):
                continue
            xs, ys, _ = zip(*corners)
            if len(set(xs)) != 2 or len(set(ys)) != 2 or min(ys) > y or max(ys) < y+1:
                continue
            # The two triangles must share a diagonal, not an outer edge.
            shared = {a, b, c} & {d, e, f}
            if len(shared) == 2:
                p, q = shared
                if p[0] != q[0] and p[1] != q[1]:
                    spans.append((min(xs), max(xs)))
    edge = x-.5
    for left, right in sorted(spans):
        if left > edge:
            break
        edge = max(edge, right)
    return edge >= x+.5


def static_art(content, level):
    for art in level.arts.values():
        if art.group is not None or art.inactive or art.spin or art.segment:
            continue
        m = content.open('art objects/' + art.name).art()
        if m.actor or not m.mesh.indices:
            continue
        def world(vertex):
            scaled = tuple(k*s for k, s in zip(vertex, art.scale))
            return tuple(k+off for k, off in zip(rotate(art.rotation, scaled), art.position))
        yield [world(v) for v in m.mesh.vertices], m.mesh.indices


def contacts(content, name):
    level = content.open('levels/' + name).level()
    if not level.tileset:
        return
    tiles = content.open('trile sets/' + level.tileset).trile_set().tiles
    attached = {a.group for a in level.arts.values() if a.group is not None}
    mobile = {tile.position for group, members in level.groups.items()
              if members.actor or members.movement or group in attached
              for tile in members.tiles}
    masonry = {i for i, t in tiles.items()
               if not (t.actor or t.immaterial or t.thin) and t.mesh.indices
               and t.size == (1, 1, 1) and t.offset == (0, 0, 0)}
    grid = {cell: tile for cell, tile in level.triles.items()
            if tile.id in masonry and not tile.overlap and cell == tile.position
            and cell not in mobile}
    props = None
    for (x, y, z), lower in grid.items():
        cell = x, y+1, z
        upper = grid.get(cell)
        if not upper:
            gap = level.triles.get(cell)
            roof = grid.get((x, y+2, z))
            # Never treat a placeholder as solid by itself. A playable
            # shelf or a door sill can have the same empty tile ID.
            if (not gap or gap.id != -1 or gap.position != cell or gap.overlap or
                    cell in mobile or not roof):
                continue
            if props is None:
                props = list(static_art(content, level))
            for side in range(4):
                if (tiles[lower.id].faces[face(side, lower.phi)] == 1 and
                        tiles[roof.id].faces[face(side, roof.phi)] != 3 and
                        sealed(props, side, (x+.5, y+1, z+.5))):
                    yield (side << 30) | (x << 20) | ((y+1) << 10) | z
            continue
        base, lid = tiles[lower.id], tiles[upper.id]
        # Uniform runs already have a dedicated check in the room loader.
        if base.surface == lid.surface and all(v == 1 for v in lid.faces.values()):
            continue
        for side in range(4):
            if (base.faces[face(side, lower.phi)] == 1 and
                    lid.faces[face(side, upper.phi)] != 3):
                if not (0 <= x < 1024 and 0 <= y+1 < 1024 and 0 <= z < 1024):
                    raise ValueError(f'{name} has a joint outside the contact grid')
                yield (side << 30) | (x << 20) | ((y+1) << 10) | z


def table(values):
    return '\n'.join('    ' + ','.join(map(str, values[i:i+10])) + ','
                     for i in range(0, len(values), 10))


def main(root, dest):
    content = Content(root)
    offsets, joints = [0], []
    for name in NAMES:
        joints.extend(sorted(contacts(content, name)))
        offsets.append(len(joints))
    if not joints:
        raise ValueError('Missing static contacts')
    data = ('static constexpr unsigned jointOffsets[] = {\n' + table(offsets) +
            '\n};\nstatic constexpr unsigned joints[] = {\n' + table(joints) + '\n};\n')
    dest.write_text(data)
    print(f'{len(joints)} projected joints from {len(NAMES)} source scenes')


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:]))
