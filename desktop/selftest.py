"""Check the packed runtime and build two disposable synthetic NitroFS images."""
from contextlib import chdir
import os
from pathlib import Path
import struct
import subprocess as sp
import sys
import tempfile

kit = Path(sys.argv[1]).resolve()
sys.path[:0] = [str(kit / name) for name in ("desktop","tools","shared/tools")]
import build
import import_game, prepare_room, audio, packed, tkinter
from support import program
from firmware import restore
from cartridge import resolve
build.setup()
assert len(packed.compressor()(bytes(1024))) < 20
sp.run([program("ffmpeg"),"-version"], check=True, stdout=sp.DEVNULL)
sp.run([program("bsdtar"),"--version"], check=True)
env = dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8")
with tempfile.TemporaryDirectory(prefix="FEZ build тест ") as tmp, chdir(tmp):
    launch=[sys.executable,"-B",kit/"desktop/build.py",Path.cwd(),"-o","Output"]
    p=sp.run(launch,env=env,stdout=sp.PIPE,stderr=sp.STDOUT,encoding="utf-8")
    print(p.stdout,flush=True)
    assert p.returncode and "Missing:" in p.stdout and not Path("Output").exists()
    root = Path("build")
    (root/"campaign").mkdir(parents=True)
    for name in ("halo","rainbow"):
        with (root/"light_tiles.inc").open("a") as out:
            out.write(name+"[1024]={"+("0,"*1024)+"};\n")
    (root/"campaign/loading.bin").write_bytes(struct.pack("<4sI80x", b"FNT1",1))
    (root/"world.pack").write_bytes(bytes(1024))
    restore()
    banks=Path("banks")
    banks.mkdir()
    files=[banks/f"part{i}.bin" for i in range(9)]
    for i,f in enumerate(files):
        f.write_bytes(bytes([i])*(2000+i))
    for mode, code in (("campaign","FZDC"),("dsi","FZDI")):
        arm = root / mode
        image=Path(code+".nds")
        build.run(build.exe("ndstool"),"-c",image,"-9",arm/"boot.elf","-7",arm/"service.elf",
                  "-h","0x4000","-g",code,"00","BUILDER","-d",banks)
        resolve(image,files)
        assert image.stat().st_size%512==0 and image.read_bytes()[12:16]==code.encode()
        print(code,"9 synthetic banks passed")
print("Standalone runtime tests passed")
