"""Assemble the offline converter from an allowlist in a new bundle directory."""
from pathlib import Path
import os
import shutil
import subprocess as sp
import sys
import host

EXE = ".exe" if os.name == "nt" else ""
SCRIPTS = "banner cartridge effects lens_source lens_rows light_tiles music reboot village_source wall_grid"
CONVERTER = """audio audit_fez data_pack dialogue fez_content glasses_mesh glasses_rows
gomez import_game import_window languages levels lighting mechanisms navigation packed
prepare_room presentation perspective portals quantum score support village vistas world"""

def stage(kit, external):
    kit.mkdir(parents=True)
    def put(src, out=None):
        target = kit / (out or src)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, target)
        if target.parent == kit / "bin":
            target.chmod(0o755)
        return target

    for name in host.TOOLS:
        put(Path("build") / (name+EXE), "bin/"+Path(name).name+EXE)
    for name in ("ffmpeg"+EXE, "ndstool"+EXE, "lz4.dll" if EXE else "lz4.dylib"):
        put(external / "bin" / name, "bin/"+name)
    for name in "build firmware window".split():
        put("desktop/"+name+".py")
    for mode in ("campaign", "dsi"):
        for name in ("boot-3246592.elf", "boot-3252224.elf", "boot-3264512.elf", "game.bin", "service.elf"):
            put(f"desktop/firmware/{mode}/{name}")
    for name in SCRIPTS.split():
        put(f"tools/{name}.py")
    put("tests/verify_cartridges.py", "tools/verify_cartridges.py")
    for name in ("village/effects", "village/step_samples", "campaign/effects"):
        put("src/"+name+".inc")
    for name in CONVERTER.split():
        put(f"shared/tools/{name}.py")
    for name in ("art","gomez","labels","levels","sounds"):
        put("shared/source/"+name+".inc")
    # Prefer the exact LZ4 that was compiled into our host tools, without
    # searching for other copies or silently switching to uncompressed data.
    packed = kit / "shared/tools/packed.py"
    source = packed.read_text(encoding="utf-8")
    a = source.index("    for path in (find_library")
    b = source.index("    # The format", a)
    packed.write_text(source[:a] + '    from pathlib import Path\n    for path in (str(Path(__file__).resolve().parents[2] / "bin" / ("lz4.dll" if sys.platform=="win32" else "lz4.dylib")),):\n' +
                      source[source.index("        if not path:", a):b] +
                      '    raise RuntimeError("Bundled LZ4 is missing")\n\n'+source[source.index("def write(",b):],
                      encoding="utf-8")
    sp.run([sys.executable, "-B", "tests/lens_route.py", "shared/tests", kit / "lens-route.txt"], check=True)


if __name__ == "__main__":
    stage(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
