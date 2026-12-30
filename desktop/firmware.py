"""Prepare asset-free ARM templates, or fill them from a local conversion."""
import hashlib
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile


FIRMWARE = Path(__file__).resolve().parent / "firmware"
MODES = ("campaign", "dsi")
TILES = ("halo", "rainbow")
# The linker reserves world.pack in RAM, aligned to 512 bytes, after Stage.
# Keep the original layouts for the two tested editions. Allow some extra
# space in a third layout for variation in compression on other hosts.
LAYOUTS = ((3246592, 8192), (3252224, 13312), (3264512, 16384))


def check(ok, message):
    if not ok:
        raise ValueError(message)


def marker(name):
    # Distinct, incompressible placeholders prevent constant folding.
    return hashlib.shake_256(name.encode("ascii")).digest(2048)


def inject(image, tiles):
    for name in TILES:
        tag = marker(name)
        check(image.count(tag) == 1, f"Expected one slot for {name}")
        image = image.replace(tag, tiles[name])
    return image


def font_offset(image, capacity):
    # launcher.s ends the first loadable segment with .startup. Preserve
    # the separate TWL segment and the ELF metadata required by ndstool.
    check(image[:6] == b"\x7fELF\x01\x01", "Invalid launcher format")
    phoff, = struct.unpack_from("<I", image, 28)
    kind, offset, addr, _, size, memory = struct.unpack_from("<6I", image, phoff)
    check(kind == 1 and addr == 0x02000000 and memory <= 0x3d0000 and
          capacity < size <= 512 * 1024 and offset + size <= len(image),
          "Unexpected launcher layout")
    start = offset + size - capacity
    check(image[start:start + capacity] == bytes(capacity), "Expected an empty font slot")
    return start


def restore():
    """Called from the conversion workspace, after generating the two lights and error font."""
    build = Path("build")
    world = (build / "world.pack").stat().st_size
    font = (build / "campaign/loading.bin").read_bytes()
    magic, count = struct.unpack_from("<4sI", font)
    check(magic == b"FNT1" and 0 < count <= 2048 and len(font) == 8 + count * 80,
          "Invalid locally generated startup font")
    layout = next(((w, f) for w, f in LAYOUTS if 0 < world <= w and len(font) <= f), None)
    check(layout, "This edition exceeds the desktop builder's memory layouts. Use the source installer.")
    reserve, capacity = layout
    source = (build / "light_tiles.inc").read_text(encoding="ascii")
    tiles = {}
    for name in TILES:
        block = re.search(name + r"\[1024\]=\{([\d,\s]+)\};", source)
        check(block, f"Missing generated light: {name}")
        pixels = [int(x) for x in re.findall(r"\d+", block[1])]
        check(len(pixels) == 1024 and max(pixels) <= 32767, f"Invalid light: {name}")
        tiles[name] = struct.pack("<1024H", *pixels)
    for mode in MODES:
        folder = FIRMWARE / mode
        dest = build / mode
        dest.mkdir(exist_ok=True)
        boot = (folder / f"boot-{reserve}.elf").read_bytes()
        start = font_offset(boot, capacity)
        boot = inject(boot, tiles)
        boot = boot[:start] + font + boot[start + len(font):]
        game = inject((folder / "game.bin").read_bytes(), tiles)
        (dest / "boot.elf").write_bytes(boot)
        (dest / "game.bin").write_bytes(game)
        shutil.copyfile(folder / "service.elf", dest / "service.elf")


def prepare():
    """Build only from public source, in a workspace with no game or prior build."""
    root = Path.cwd()
    with tempfile.TemporaryDirectory(prefix="fez-arm-") as tmp:
        work = Path(tmp)
        for folder in ("src", "tools", "tests", "shared/source", "shared/tools"):
            shutil.copytree(root / folder, work / folder,
                            ignore=shutil.ignore_patterns("._*", "__pycache__", ".DS_Store"))
        shutil.copyfile(root / "Makefile", work / "Makefile")
        build = work / "build"
        (build / "campaign").mkdir(parents=True)
        # player.py places the wall grid entirely inside #ifndef __arm__.
        for empty in ("wall_grid.inc", "room.pack"):
            (build / empty).touch()
        with (build / "light_tiles.inc").open("w", encoding="ascii") as out:
            for name in TILES:
                samples = struct.unpack("<1024H", marker(name))
                out.write(f"static constexpr uint16_t {name}[1024]={{")
                out.write(",".join(map(str, samples)) + "};\n")
        blank = ("wall_grid.inc", "room.pack", "light_tiles.inc", "campaign/loading.bin", "world.pack")
        make = ["make", "-j4", "PROFILE=release", "PORT=shared", "DSI_DEPS=deps"]
        for item in blank:
            make.extend(("-o", "build/" + item))
        (work / "deps").symlink_to(root / "deps", target_is_directory=True)
        output = work / "templates"
        for mode in MODES:
            (output / mode).mkdir(parents=True)
        for reserve, capacity in LAYOUTS:
            (build / "campaign/loading.bin").write_bytes(bytes(capacity))
            (build / "world.pack").write_bytes(bytes(reserve))
            # Files can have the same timestamp on coarse-grained filesystems.
            (build / "campaign/launcher.o").unlink(missing_ok=True)
            for mode in MODES:
                (build / mode / "boot.elf").unlink(missing_ok=True)
            targets = [f"build/{mode}/{item}" for mode in MODES
                       for item in ("boot.elf", "service.elf", "game.bin")]
            subprocess.run([*make, *targets, "launcher-stack-test"], cwd=work, check=True)
            for mode in MODES:
                folder = output / mode
                for item in ("service.elf", "boot.elf", "game.bin"):
                    src = build / mode / item
                    dest = folder / (f"boot-{reserve}.elf" if item == "boot.elf" else item)
                    if item.endswith(".elf"):
                        subprocess.run(["arm-none-eabi-objcopy", "-S", "--remove-section=.comment",
                                        src, dest], check=True)
                    else:
                        shutil.copyfile(src, dest)
                    data = dest.read_bytes()
                    check(not any(p in data for p in (b"/Users/", b"/private/", b"/Volumes/", b"/home/")),
                          "Unexpected host path in firmware")
                    if item == "boot.elf":
                        font_offset(data, capacity)
                    if item != "service.elf":
                        inject(data, {n: bytes(2048) for n in TILES})
        shutil.copytree(output, FIRMWARE, dirs_exist_ok=True)


if __name__ == "__main__":
    prepare()
