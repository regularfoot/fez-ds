"""Download verified, redistributable tools on the packaging host only."""
import hashlib
from pathlib import Path
import platform
import subprocess as sp
import sys

PYTHONS = {
    "aarch64-apple-darwin": "d48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8",
    "x86_64-apple-darwin": "f42a1c210e73a27dcbecb5bafc0ef6733b5d9f2606c73fc714ecef3e3428cfc0",
    "x86_64-pc-windows-msvc": "8eeb270d51cc9cd544cb6c314719f170b251859b61016ec7915494d016ef5932",
}
TARGET = ("x86_64-pc-windows-msvc" if sys.platform == "win32" else
          "aarch64-apple-darwin" if platform.machine() == "arm64" else "x86_64-apple-darwin")


def get(file, url, digest):
    if not Path(file).is_file():
        sp.run(["curl", "-fsSL", "--retry", "4", "-o", file, url], check=True)
    if hashlib.sha256(Path(file).read_bytes()).hexdigest() != digest:
        raise ValueError(f"Bad download: {file}")
    print("Verified", file, flush=True)
    sp.run(["tar", "-xf", file], check=True)


if __name__ == "__main__":
    get("python.tar.gz", "https://github.com/astral-sh/python-build-standalone/releases/download/"
        f"20261215/cpython-3.13.18%2B20261215-{TARGET}-install_only_stripped.tar.gz", PYTHONS[TARGET])
    get("ffmpeg-7.1.3.tar.xz", "https://ffmpeg.org/releases/ffmpeg-7.1.3.tar.xz",
        "f0bf043299db9e3caacb435a712fc541fbb07df613c4b893e8b77e67baf3adbe")
    get("lz4-1.10.0.tar.gz", "https://github.com/lz4/lz4/releases/download/v1.10.0/lz4-1.10.0.tar.gz",
        "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b")
    get("ndstool.tar.gz", "https://codeload.github.com/devkitPro/ndstool/tar.gz/76e8b681bb225d945a48852821e03114e6c7ce1c",
        "6db5f7d7846961c2b091e17f5ec8a1b60c1e6307abf12bef73b36ee04051b418")
    if sys.platform == "win32":
        from ndstool_win import adapt
        adapt(next(Path.cwd().glob("ndstool-*/source/ndstree.cpp")))
