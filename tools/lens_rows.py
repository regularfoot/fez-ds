"""Use the DS exporter to select original wall texels absent from its mesh."""
import struct
import subprocess

RECT = struct.Struct("<6h")
MASK = struct.Struct("<5h16H")


def lookup(exporter, data, scene, groups, stops):
    raw = bytearray()
    for side, faces in enumerate(groups):
        for q in faces:
            if not q.door:
                raw += RECT.pack(q.x0, q.y0, q.x1, q.y1, q.z, side)
    masks = subprocess.check_output([exporter, "--walls", data, scene, stops], input=raw)
    return list(MASK.iter_unpack(masks))
