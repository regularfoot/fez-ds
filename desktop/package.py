"""Package and test an isolated Mac or Windows offline builder."""
import os
import hashlib
from pathlib import Path
import plistlib
import shutil
import subprocess as sp
import sys
from stage import stage
from fetch import TARGET

mac = sys.platform == "darwin"
arch = {"aarch64-apple-darwin":"macOS-Apple-Silicon", "x86_64-apple-darwin":"macOS-Intel",
        "x86_64-pc-windows-msvc":"Windows-x64"}[TARGET]
out = Path("bundle").resolve()
out.mkdir()
app = out/"FEZ DS Builder.app"
base = app/"Contents/Resources" if mac else out
exe = app/"Contents/MacOS/Builder" if mac else out/"FEZ DS Builder.exe"
python = base/("python/bin/python3" if mac else "python/python.exe")
kit = base/"kit"
external = Path(os.environ.get("BUILDER_EXTERNAL", ".")).resolve()

exe.parent.mkdir(parents=True,exist_ok=True)
shutil.copyfile(external/("launcher" if mac else "launcher.exe"),exe)
exe.chmod(0o755)
if mac:
    with (app/"Contents/Info.plist").open("wb") as file:
        plistlib.dump(dict(CFBundleName="FEZ DS Builder", CFBundleDisplayName="FEZ DS Builder",
            CFBundleIdentifier="com.github.regularfoot.fezds.builder",CFBundlePackageType="APPL",
            CFBundleVersion="2",CFBundleShortVersionString="1.0.1",CFBundleExecutable="Builder",
            NSHighResolutionCapable=True),file)
shutil.copytree(external/"python",base/"python",symlinks=mac,
                ignore=shutil.ignore_patterns("._*", "__pycache__", "pip", "ensurepip", "pip-*.dist-info", "pip3*"))
stage(kit, external)
licenses=out/"Licenses"
licenses.mkdir()
for name,source in {
    "FEZ-DS.md":Path("NOTICE.md"),
    "FEZ-3DS.md":Path("shared/NOTICE.md"),
    "LZ4.txt":external/"lz4-1.10.0/lib/LICENSE",
    "FFmpeg-LGPL.txt":external/"ffmpeg-7.1.3/COPYING.LGPLv2.1",
    "ffmpeg-7.1.3.tar.xz":external/"ffmpeg-7.1.3.tar.xz",
    "importer_ffmpeg.sh":Path("shared/tools/importer_ffmpeg.sh"),
    "ndstool.tar.gz":external/"ndstool.tar.gz",
    "ndstool-GPL.txt":next(external.glob("ndstool-*/COPYING")),
    "deps.sh":Path("desktop/deps.sh"),
    "ndstool_win.py":Path("desktop/ndstool_win.py"),
}.items():
    shutil.copyfile(source,licenses/name)
shutil.copyfile("desktop/Readme.txt",out/"Readme.txt")
sp.run([sys.executable,"desktop/python_notices.py",licenses],check=True)
if mac:
    sp.run(["codesign","--force","--sign","-","--deep",app],check=True)
env={k:v for k,v in os.environ.items() if not k.startswith(("PYTHON","TCL_","TK_"))}
env.update(PYTHONDONTWRITEBYTECODE="1",PYTHONUTF8="1",PATH="/usr/bin:/bin" if mac else
           str(Path(os.environ["SystemRoot"])/"System32"))
for cmd in ([python,"-B","desktop/selftest.py",kit],[exe,"--self-test"]):
    sp.run(cmd,env=env,check=True,timeout=100)
archive = Path(f"FEZ-DS-Builder-v1.0.1-{arch}.zip")
if mac:
    sp.run(["ditto","-c","-k","--norsrc",out,archive],check=True)
else:
    shutil.make_archive(str(archive.with_suffix("")),"zip",out)
print(archive,archive.stat().st_size,hashlib.sha256(archive.read_bytes()).hexdigest())
