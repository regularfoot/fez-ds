"""Read the boot bitmap from the same local game as the sound and village assets."""
from pathlib import Path
import sys
from fez_content import Content

boot = Content(sys.argv[1]).open("other textures/reboot/boot").texture()
if (boot.w, boot.h) != (512, 360):
    raise ValueError(f"Unexpected reboot screen dimensions {boot.w}x{boot.h}")
Path(sys.argv[2]).write_bytes(boot.pixels)
