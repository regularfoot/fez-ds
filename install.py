#!/usr/bin/env python3
"""Build a private pair of Nintendo DS cartridges using a local FEZ installation."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

ROOT = Path(__file__).resolve().parent
REV = "842b51b9c937249f9d540b28922fdfeeac8e957f"
UPSTREAM = "https://github.com/regularfoot/fez-3ds.git"


def run(*cmd):
    sp.run(cmd, check=True)


def nonempty(path):
    if not path.exists():
        raise ValueError(f"Missing input: {path}")
    return path.resolve()


def checksum(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def engine(checkout):
    # Extract just the pinned source tree. No project build directory or local edits.
    if checkout:
        git = ["git", "-C", checkout]
    else:
        run("git", "init", "-q", "engine")
        git = ["git", "-C", "engine"]
        run(*git, "fetch", "--quiet", "--no-tags", "--depth=1", UPSTREAM, REV)
    Path("shared").mkdir()
    with open("shared.tar", "wb") as stream:
        sp.run([*git, "archive", REV, "source", "tools", "tests", "NOTICE.md"],
               check=True, stdout=stream)
    run("bsdtar", "-xf", "shared.tar", "-C", "shared")


def build(args):
    env = os.environ
    env.pop("PYTHONOPTIMIZE", None)
    env.pop("MAKEFLAGS", None)
    env.pop("MFLAGS", None)
    env.pop("PYTHONPATH", None)
    env.update(PYTHONDONTWRITEBYTECODE="1", COPYFILE_DISABLE="1")
    env["PATH"] = str(Path(sys.executable).parent) + os.pathsep + env["PATH"]
    for tool in ("git", "make", "python3", "c++", "bsdtar", "ffmpeg", "ndstool",
                 "arm-none-eabi-as", "arm-none-eabi-gcc", "arm-none-eabi-g++", "arm-none-eabi-objcopy"):
        if not shutil.which(tool):
            raise ValueError(f"Install {tool} or add it to PATH. See README.md.")
    env["FEZ_JOBS"] = str(args.jobs)
    if args.output.is_symlink():
        raise ValueError("Choose a new directory for the output.")
    dest = args.output.resolve()
    if dest.exists() or dest.is_symlink():
        raise ValueError(f"Choose a new output directory. {dest} already exists.")
    dest.parent.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(dest.parent).free < 4 * (1 << 30):
        raise ValueError("Allow 4 GiB of free workspace on the output volume.")
    game = nonempty(args.game)
    second = nonempty(args.extra_language) if args.extra_language else None
    artwork = nonempty(args.icon) if args.icon else None
    port = nonempty(args.shared) if args.shared else None
    deps = nonempty(args.deps) if args.deps else None
    before = Path.cwd()
    with tempfile.TemporaryDirectory(prefix=".fez-ds-", dir=dest.parent) as temp:
        try:
            os.chdir(temp)
            print("1/4  Preparing the pinned engine and storage drivers", flush=True)
            engine(port)
            for name in ("src", "tests", "tools"):
                shutil.copytree(ROOT / name, name, ignore=shutil.ignore_patterns("._*", "__pycache__", ".DS_Store"))
            shutil.copyfile(ROOT / "Makefile", "Makefile")
            make = ["make", "-j", str(args.jobs), "PROFILE=release", "PORT=shared", "FEZ_CONTENT=game"]
            Path("game").symlink_to(game)
            if artwork:
                Path("artwork").symlink_to(artwork)
                make.append("ICON_SOURCE=artwork")
            if deps:
                for folder in ("libnds", "fatfs"):
                    nonempty(deps / folder / ".git")
                Path("deps").symlink_to(deps)
                make.append("DSI_DEPS=deps")
            run(*make, "build/dsi/vendor/ready", "build/fez-icon.bmp")
            print("2/4  Importing and checking your local game data", flush=True)
            importer = [sys.executable, "-B", "shared/tools/import_game.py", "--output", "build/data16"]
            run(*importer, game, *(["--extra-language", second] if second else []))
            run(*importer, "--verify")
            print("3/4  Building DS and DSi cartridges", flush=True)
            run(*make, "release")
            print("4/4  Verifying both cartridges", flush=True)
            run(sys.executable, "-B", "tests/verify_cartridges.py", "Fez.nds", "build/dsi/Fez.nds",
                "--turns", "--world", "build/world.pack")
            result = Path("result")
            result.mkdir()
            entries = []
            for name, src in (("FEZ-DS.nds", "Fez.nds"), ("FEZ-DSi.nds", "build/dsi/Fez.nds")):
                path = result / name
                Path(src).rename(path)
                entries.append(f"{checksum(path)}  {name}\n")
            (result / "SHA256SUMS").write_text("".join(entries), encoding="ascii")
            if dest.exists() or dest.is_symlink():
                raise ValueError(f"Output directory now exists: {dest}")
            result.rename(dest)
        finally:
            os.chdir(before)
    print(f"Verified files ready in {dest}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="Local FEZ 1.12 installation, .app or Content directory")
    parser.add_argument("-o", "--output", type=Path, default=Path("output"), help="New local directory")
    parser.add_argument("--extra-language", type=Path, help="Optional second local edition")
    parser.add_argument("--icon", type=Path, help="Optional local SMDH icon.bin or homebrew CIA with SMDH")
    parser.add_argument("--shared", type=Path, help="Local FEZ3DS Git checkout containing the pinned revision")
    parser.add_argument("--deps", type=Path, help="Local parent directory of pinned libnds and fatfs checkouts")
    parser.add_argument("-j", "--jobs", type=int, default=4, choices=range(1, 17))
    if sys.version_info < (3, 11) or not __debug__:
        parser.error("Use Python 3.11 or newer with assertions enabled.")
    try:
        build(parser.parse_args())
    except (ValueError, OSError, sp.CalledProcessError) as err:
        raise SystemExit(f"Build stopped: {err}") from None


if __name__ == "__main__":
    main()

