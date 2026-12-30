"""Rebase input sequences on the corrected DS geometry. Preserve each goal."""
from itertools import groupby
from pathlib import Path
from zlib import crc32


def arrivals(source):
    updates = {}
    for line in Path('tests/approaches.txt').read_text().splitlines():
        if line.startswith('#') or not line:
            continue
        checksum, tape = line.split(maxsplit=1)
        room, start, target, _ = tape.split(maxsplit=3)
        key = room, start, target
        if key in updates:
            raise ValueError(f"Duplicate DS approach {key}")
        updates[key] = int(checksum, 16), tape
    lines = source.splitlines()
    for i, line in enumerate(lines):
        key = tuple(line.split()[:3])
        if key not in updates:
            continue
        checksum, tape = updates.pop(key)
        # When a donor recording changes, exercise that new input directly.
        if crc32(line.encode()) == checksum:
            lines[i] = tape
    assert not updates, updates
    return '\n'.join(lines)+'\n'


def pull_up(line, ticks):
    # Existing Up no longer interrupts a fresh catch. Press Up+A for
    # one tick in the recording, with the original duration unchanged.
    if line.startswith("press "):
        buttons = []
        for field in line.split()[1:]:
            mask, count = map(int, field.split(":"))
            buttons.extend([mask] * count)
    elif line.startswith("pad ") and line.endswith(" u"):
        buttons = [64] * int(line.split()[1])
    else:
        raise ValueError(f"Expected a sequence with Up held, got {line}")
    for t in map(int, ticks):
        if not 0 <= t < len(buttons) or buttons[t] not in (64, 80, 96):
            raise ValueError(f"Expected Up held on tick {t} in {line}")
        buttons[t] = 65
    return "press " + " ".join(f"{mask}:{len(list(frames))}" for mask, frames in groupby(buttons))


def old_inputs(text):
    """The short and long recordings share the first NATURE_HUB pickup."""
    # The 3DS recordings dated 27 December 19:11 include their own grip
    # timing and Bell Tower route. Retain the old adapter for earlier copies.
    prefix, mark, _ = text.partition("mark forest-high")
    if not mark:
        raise ValueError("Missing NATURE_HUB checkpoint")
    buttons = next(line for line in reversed(prefix.splitlines()) if line.startswith("press "))
    return crc32(buttons.encode()) == 0xc32d0afd


def rebase(text, name):
    """Update buttons only at named checkpoints of the supplied recordings.

    A route is rejected if the upstream input under a mark has changed.
    No expected items, door numbers, marks or game state come from the patch.
    """
    updates = {}
    legacy = old_inputs(text)
    rows = Path(__file__).with_name("controls.txt").read_text().splitlines()
    if legacy:
        rows = [r for r in rows if r.startswith("giant-owl-prize ")]
        rows.extend(Path(__file__).with_name("controls_legacy.txt").read_text().splitlines())
    for row in rows:
        if not row or row.startswith("#"):
            continue
        label, number, checksum, change = row.split(maxsplit=3)
        key = label, int(number)
        if key in updates:
            raise ValueError(f"Duplicate controller change {key}")
        updates[key] = int(checksum, 16), change
    lines = text.splitlines()
    label, number = None, 0
    for i, line in enumerate(lines):
        if line.startswith("mark "):
            label, number = line[5:], 0
        if not line.startswith(("press ", "pad ", "reach", "suspend ")):
            continue
        number += 1
        key = label, number
        if key not in updates:
            continue
        expected, change = updates.pop(key)
        if crc32(line.encode()) != expected:
            raise ValueError(f"Recheck donor input at {name} {key}")
        if change.startswith("pull "):
            change = pull_up(line, change.split()[1:])
        # An extra minute passes before the clock on this longer route.
        clock = key == ("hand-blue-wait", 1) and line == "suspend 55" and change == "suspend 54"
        if not clock and not (line.startswith(("pad ", "press ")) and change.startswith("press ")):
            raise ValueError(f"Invalid controller change at {key}")
        lines[i] = change
    if name == "atlas" and updates:
        raise ValueError(f"Missing checkpoints in Atlas {list(updates)}")
    if legacy and "door lighthouse_house_a" in lines:
        # Keep the original pickup assertion. Also stop on the visible
        # shelf before the second jump, never on a covered wall joint.
        i = lines.index("check i0", lines.index("door lighthouse_house_a"))
        if lines[i-1] != "falls 0":
            raise ValueError("Recheck the lighthouse route")
        lines[i:i+1] = ["check y 0 4 0 -1 1",
                        "press 256:27 32:13 33:38 64:2 65:1 64:13 0:34 256:27 32:1",
                        lines[i], "idle"]
    if not legacy:
        # Only the button strings can differ. This also protects every
        # upstream mark, item check, geometry check and wait duration.
        assert all(a == b or (a.startswith("press ") and b.startswith("press "))
                   for a, b in zip(text.splitlines(), lines, strict=True))
        return "\n".join(lines)+"\n"
    # Reach the uncovered cap one row above the buried ledge on both trips.
    return ("\n".join(lines)+"\n").replace("check y 0 161 0 -1 1", "check y 0 162 0 -1 1")
