"""Install offline notices for the three pinned Python runtimes in fetch.py."""
from hashlib import sha256
from pathlib import Path
import sys


NAMES = """bzip2 cpython expat libffi liblzma libuuid mpdecimal openssl-3
python-build-standalone sqlite tcl thread tix tk zlib zstd""".split()
DIGEST = "da5f2eccecb12b725685ab31990cd7935d4492e8d4a5c01786cc0aa47c1442f7"
INDEX = """Python runtime for FEZ DS Builder

The builder uses CPython 3.13.18 from python-build-standalone 20261215.
The selected install_only_stripped distribution depends on the platform.
The desktop package omits pip and build caches. Find the license texts
in the Python subfolder. These notices cover both macOS architectures
and Windows x64. The exact set of native libraries varies by platform.

CPython license and incorporated software acknowledgements
https://github.com/python/cpython/blob/v3.13.18/LICENSE
https://github.com/python/cpython/blob/v3.13.18/Doc/license.rst

Runtime distributions, build source and dependency notices
https://github.com/astral-sh/python-build-standalone/releases/tag/20261215
https://github.com/astral-sh/python-build-standalone/tree/e71e6429170678ded6b7c5033cb9a71254df6260
See LICENSE and the LICENSE.*.txt files there for the build project,
bzip2, Expat, libffi, liblzma, libuuid, mpdecimal, OpenSSL, SQLite, Tcl,
Tix, zlib and Zstandard. The file pythonbuild/downloads.json identifies
the upstream source versions and checksums.

macOS Tcl/Tk 9.0.5 and Thread 3.0.7
https://github.com/tcltk/tcl/blob/core-9-0-5/license.terms
https://github.com/tcltk/tk/blob/core-9-0-5/license.terms
https://github.com/tcltk/thread/blob/e770e843d376630718b317b5ac7f7727c78b95e3/license.terms

Windows Tcl/Tk 8.6.15 and Tix 8.4.3
https://github.com/python/cpython-bin-deps/tree/c807be2b19bafc06767b2ed8afec4d5f9a9553b2/amd64
"""


def install(folder):
    source = Path(__file__).with_name("licenses")
    names = [f"LICENSE.{name}.txt" for name in NAMES] + ["CPython-incorporated.rst"]
    digest = sha256()
    contents = {}
    for name in sorted(names):
        # Normalize checkout line endings before comparing macOS and Windows.
        data = (source / name).read_text(encoding="utf-8").encode("utf-8")
        digest.update(name.encode("ascii") + b"\0" + data)
        contents[name] = data
    if digest.hexdigest() != DIGEST:
        raise ValueError("Check Python notices against the pinned upstream licenses.")
    out = folder / "Python"
    out.mkdir(parents=True, exist_ok=True)
    for name, data in contents.items():
        (out / name).write_bytes(data)
    (folder / "Python.txt").write_text(INDEX, encoding="utf-8")
    print(f"Verified {len(contents)} Python license and acknowledgement files.")


if __name__ == "__main__":
    install(Path(sys.argv[1]))
