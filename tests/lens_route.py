"""Assemble the supplied, verified controller path without writing to the donor."""
from pathlib import Path
import subprocess
import sys
import tempfile

from routes_ds import rebase


def main():
    source, dest = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="lens-route-") as work:
        subprocess.run([sys.executable, "-B", source / "routes.py", work], check=True)
        route = rebase((Path(work) / "atlas.txt").read_text(), "atlas")
        dest.write_text(route)


if __name__ == "__main__":
    main()

