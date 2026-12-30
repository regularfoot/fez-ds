"""Report the largest statically visible ARM9 launcher call path from GCC.

Use the same translation unit as the game. This catches nested frame buffers
even if each one passes -Wstack-usage. External routines, indirect callbacks
and interrupts still need headroom and the emulator's stack-pointer trace.
"""
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
import re
import sys

# start.S sets SP to 0x023e0000. music.h places 8192 signed 16-bit samples
# at 0x023d0000. An ARM9 stack growing into them races playback on ARM7.
LIMIT = 0x023e0000 - (0x023d0000 + 8192 * 2)
NODE = re.compile(r'node: .*?title: "([^"]+)" label: "(.*?)\\n.*?\\n(\d+) bytes \(([^)]+)\)')
EDGE = re.compile(r'edge: .*?sourcename: "([^"]+)" targetname: "([^"]+)"')


def check(path):
    sizes, labels, calls = {}, {}, defaultdict(set)
    for line in path.read_text().splitlines():
        node = NODE.match(line)
        if node:
            key, label, size, kind = node.groups()
            if kind not in ("static", "dynamic,bounded"):
                raise ValueError(f"{path}: unbounded stack in {label}")
            sizes[key] = int(size)
            labels[key] = label.partition("(")[0].split()[-1]
        elif edge := EDGE.match(line):
            calls[edge[1]].add(edge[2])
    if not {"play", "restoreLauncher"} <= sizes.keys() or "playGame" not in labels.values():
        raise ValueError(f"{path}: missing launcher functions in GCC stack report")

    active = set()

    @lru_cache(None)
    def deepest(name):
        if name in active:
            raise ValueError(f"{path}: recursion in {labels[name]}")
        active.add(name)
        n, tail = max((deepest(c) for c in calls[name] if c in sizes), default=(0, ()))
        active.remove(name)
        return sizes[name] + n, (name,) + tail

    for start in ("play", "restoreLauncher"):
        if not any(labels.get(c) == "playGame" for c in calls[start]):
            raise ValueError(f"{path}: no gameplay path from {start}")
        n, chain = deepest(start)
        print(f"{path}: {n} of {LIMIT} bytes, {LIMIT-n} left on direct calls")
        print(" -> ".join(f"{labels[key]} ({sizes[key]})" for key in chain))
        if n >= LIMIT:
            raise ValueError(f"{path}: ARM9 stack reaches music PCM")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("expected GCC .ci files from -fcallgraph-info=su")
    for filename in sys.argv[1:]:
        check(Path(filename))
