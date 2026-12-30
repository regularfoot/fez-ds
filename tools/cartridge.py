"""Build a cartridge without persistent staging copies, then verify every bank."""
import mmap
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

MARKER = b"FEZ-DS-ROM-FILE-INDEX-v1"
CHUNK = 1024 * 1024


def same(image, offset, source, size):
    with source.open("rb") as stream:
        for i in range(0, size, CHUNK):
            n = min(CHUNK, size - i)
            if stream.read(n) != image[offset+i:offset+i+n]:
                return False
        return not stream.read(1)


def resolve(rom, files):
    # A full campaign is close to half a gigabyte. Keep the binary read-only
    # until all banks agree, then patch just the bank directory in ARM9.
    if len(files) not in (3, 7, 8, 9):
        raise ValueError("Expected the village or campaign bank set")
    with rom.open("r+b") as output:
        with mmap.mmap(output.fileno(), 0, access=mmap.ACCESS_READ) as image:
            if len(image) < 512:
                raise ValueError("Missing NDS header")
            offset, _, _, code = struct.unpack_from("<4I", image, 0x20)
            fat, length = struct.unpack_from("<II", image, 0x48)
            if (not offset or offset+code > len(image) or length % 8 or
                    fat+length > len(image) or length < 8*len(files)):
                raise ValueError("Invalid NDS header or NitroFS allocation table")
            address = image.find(MARKER, offset, offset+code)
            if (address < offset or address+8*len(files) > offset+code or
                    image.find(MARKER, address+1, offset+code) != -1):
                raise ValueError("Expected one ARM9 bank directory")
            if any(image[address+len(MARKER):address+8*len(files)]):
                raise ValueError("ARM9 bank directory is too small")
            entries = list(struct.iter_unpack("<II", image[fat:fat+length]))
            directory = bytearray()
            for source in files:
                size = source.stat().st_size
                for index, (start, end) in enumerate(entries):
                    if (end-start == size and start >= 32768 and start % 512 == 0
                            and end <= len(image) and size and same(image, start, source, size)):
                        directory.extend(struct.pack("<II", start, size))
                        entries.pop(index)
                        print(source, start, size)
                        break
                else:
                    raise ValueError(f"Bank missing or changed in cartridge: {source}")
            padding = -len(image) % 512
        output.seek(address)
        output.write(directory)
        if padding:
            output.seek(0, os.SEEK_END)
            output.write(b"\xff" * padding)
        output.flush()
        output.seek(address)
        if output.read(len(directory)) != directory:
            raise OSError("ARM9 bank directory readback failed")


def build(rom, files, command):
    # Stage links in the system temp area so the project can live on exFAT.
    # A temporary output beside the target preserves a working ROM on error.
    if not command or rom.is_symlink() or len({p.name for p in files}) != len(files):
        raise ValueError("Expected a regular target and distinct bank names")
    with tempfile.TemporaryDirectory(prefix="fez-banks-") as banks, \
            tempfile.TemporaryDirectory(prefix=".fez-build-", dir=rom.parent) as tmp:
        for source in files:
            dest = Path(banks) / source.name
            try:
                dest.symlink_to(source.resolve(strict=True))
            except (OSError, NotImplementedError):
                shutil.copyfile(source, dest)
        staged = Path(tmp) / "image.nds"
        subprocess.run([command[0], "-c", str(staged), *command[1:], "-d", banks], check=True)
        resolve(staged, files)
        os.replace(staged, rom)


if __name__ == "__main__":
    if sys.argv[1] == "--pack":
        split = sys.argv.index("--")
        build(Path(sys.argv[2]), list(map(Path, sys.argv[3:split])), sys.argv[split+1:])
    else:
        resolve(Path(sys.argv[1]), list(map(Path, sys.argv[2:])))

