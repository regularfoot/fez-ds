"""Build the two private cartridges with the offline desktop packers."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import chdir
import hashlib
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

import firmware

KIT = Path(__file__).resolve().parents[1]
TOOLS = KIT / "tools"
SHARED = KIT / "shared" / "tools"
BIN = KIT / "bin"
WIN = os.name == "nt"
EXT = ".exe" if WIN else ""
DATA = Path("build/data16")
CAMP = Path("build/campaign")
sys.path[:0] = [str(TOOLS), str(SHARED)]
import cartridge
from fez_content import installed
from support import program


def setup():
    for key in ("PYTHONOPTIMIZE", "PYTHONHOME"):
        os.environ.pop(key, None)
    os.environ.update(PYTHONPATH=str(SHARED), PYTHONUTF8="1", PYTHONNOUSERSITE="1",
                      PYTHONIOENCODING="utf-8", PYTHONDONTWRITEBYTECODE="1")
    system = Path(os.environ["SystemRoot"]) / "System32" if WIN else Path("/usr/bin")
    os.environ["PATH"] = os.pathsep.join(map(str, (BIN, system)))
    for tool in ("bsdtar", "ffmpeg"):
        program(tool)
    if not __debug__:
        raise ValueError("The builder needs Python assertions enabled.")


def run(*cmd, stdout=None):
    sp.run([str(x) for x in cmd], check=True, stdout=stdout,
           creationflags=getattr(sp, "CREATE_NO_WINDOW", 0))


def script(name, *args):
    run(sys.executable, "-Bu", TOOLS / name, *args)


def exe(name):
    return BIN / (name + EXT)


def step(n, title):
    print(f"{n}/8  {title}", flush=True)


def import_game(game):
    step(2, "Import rooms and sounds")
    importer = [sys.executable, "-Bu", SHARED / "import_game.py", "--output", DATA]
    run(*importer, game)
    run(*importer, "--verify")


def village(game):
    step(3, "Prepare the village and surfaces")
    shutil.copytree(KIT / "src", "src")
    (CAMP / "smooth").mkdir(parents=True)
    script("banner.py", game, "build/fez-icon.bmp")
    script("light_tiles.py", DATA / "navigation.bin", "build/light_tiles.inc")
    script("wall_grid.py", game, "build/wall_grid.inc")
    script("village_source.py", game, "build/summit.bin")
    run(exe("house-pack"), DATA, "build/room.pack", "build/house-icon.bmp")
    for extra in ("village", "tower"):
        run(exe("village-pack"), DATA, "--extra", extra)
    run(exe("village-pack"), DATA, "build/world.pack", "build/room.pack", "build/summit.bin")
    run(exe("loading"), "build/world.pack", CAMP / "loading.bin")
    firmware.restore()


def presentation(game):
    script("effects.py", game, CAMP / "effects.bin", "src/campaign/effects.inc")
    script("reboot.py", game, CAMP / "boot.rgba")
    run(exe("opening"), DATA / "panel.bin", CAMP / "splash.bin", CAMP / "boot.rgba")
    run(exe("film"), CAMP / "film.bin", DATA / "noise.bin")
    run(exe("cards"), DATA, CAMP / "cards.bin", DATA / "languages.bin")
    with (CAMP / "opening.bin").open("wb") as target:
        for part in ("splash", "film", "cards"):
            with (CAMP / (part + ".bin")).open("rb") as source:
                shutil.copyfileobj(source, target)
    run(exe("village-pack"), DATA, "--turns", "build/world.pack", CAMP / "turns.bin")
    script("music.py", exe("player"), DATA / "audio.bin", CAMP / "music.bin")


def route():
    step(5, "Trace the camera route")
    shutil.copyfile(KIT / "lens-route.txt", CAMP / "lens-route.txt")
    with (CAMP / "lens-route.log").open("wb") as log:
        run(exe("recorder"), DATA, CAMP / "lens-route.txt", CAMP / "lens-route.bin", stdout=log)
    run(exe("lens-walk"), DATA, CAMP / "lens-trail.bin", CAMP / "lens-route.bin", "--trail")
    run(exe("lens-walk"), DATA, CAMP / "lens-walk.bin", CAMP / "lens-trail.bin")


def rooms(game):
    step(6, "Render rooms and turns")
    export = exe("export")
    script("lens_source.py", game, CAMP / "lens.bin", export, DATA, CAMP / "lens-walk.bin")
    run(export, DATA, CAMP / "places.bin", CAMP / "lens.bin", CAMP / "lens-walk.bin")
    run(export, "--turns", DATA, CAMP / "places.bin", CAMP / "smooth/places.bin")


def assemble():
    step(7, "Assemble both cartridges")
    result = Path("result")
    result.mkdir()
    images = []
    # Only ASCII relative filenames reach the native packer, even on Windows.
    for model, mode, code, title, banner in (
        ("DS", "campaign", "FZDC", "FEZCAMPAIGN", "FEZ - DS;Slot-1 / DSi SD;Nintendo DS / DS Lite"),
        ("DSi", "dsi", "FZDI", "FEZDSI", "FEZ - DSi;SD Card;Nintendo DSi"),
    ):
        arm = Path("build") / mode
        image = result / f"FEZ-{model}.nds"
        files = [Path("build/village.pack"), Path("build/tower.pack"), CAMP / "effects.bin",
                 arm / "game.bin", CAMP / "smooth/places.bin", CAMP / "opening.bin",
                 CAMP / "music.bin", Path("build/world.pack"), CAMP / "turns.bin"]
        banks = Path("banks")
        banks.mkdir(exist_ok=True)
        for src in files:
            dst = banks / src.name
            if dst.exists():
                if dst.name != "game.bin":
                    continue
                dst.unlink()
            try:
                os.link(src, dst)
            except OSError:
                shutil.copyfile(src, dst)
        run(exe("ndstool"), "-c", image, "-9", arm / "boot.elf", "-7", arm / "service.elf",
            "-h", "0x4000", "-g", code, "00", title, "-b", "build/fez-icon.bmp", banner,
            "-d", banks)
        cartridge.resolve(image, files)
        images.append(image)
    step(8, "Verify and save")
    script("verify_cartridges.py", *images, "--turns", "--world", "build/world.pack",
           "--tower", "build/tower.pack")
    with (result / "SHA256SUMS").open("w", encoding="ascii", newline="\n") as out:
        for path in images:
            with path.open("rb") as stream:
                out.write(hashlib.file_digest(stream, "sha256").hexdigest() + "  " + path.name + "\n")
    return result


def build(game, dest):
    step(1, "Check local game files")
    setup()
    game = game.resolve()
    installed(game)
    dest = dest.absolute()
    if dest.exists() or dest.is_symlink():
        raise ValueError(f"Choose a new folder. Already exists: {dest}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(dest.parent).free < 4 * (1 << 30):
        raise ValueError("Allow 4 GiB free space in the output location.")
    with tempfile.TemporaryDirectory(prefix="fez-", dir=dest.parent) as tmp, chdir(tmp):
        Path("build").mkdir()
        import_game(game)
        village(game)
        step(4, "Build the two screens and audio")
        with ThreadPoolExecutor(max_workers=1) as pool:
            other = pool.submit(presentation, game)
            route()
            if other.done():
                other.result()
            rooms(game)
            other.result()
        result = assemble()
        if dest.exists() or dest.is_symlink():
            raise ValueError(f"Output already exists: {dest}")
        result.rename(dest)
    print(f"Verified files ready in {dest}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("-o", "--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        build(args.game, args.output)
    except sp.CalledProcessError as err:
        raise SystemExit(f"Build stopped in {Path(err.cmd[1] if err.cmd[0] == sys.executable else err.cmd[0]).name} (exit {err.returncode}). See the build log.")
    except (ValueError, OSError) as err:
        raise SystemExit(str(err))
