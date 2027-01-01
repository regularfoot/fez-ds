"""Prepare pinned libnds SD and FatFs sources in the DSi build folder."""
from pathlib import Path
import re
import subprocess
import sys

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)

def source(name, upstream, revision):
    root = Path(sys.argv[2] if len(sys.argv) > 2 else out) / name
    if not root.is_dir():
        subprocess.run(["git", "clone", "--no-checkout", "--filter=blob:none",
                        "https://github.com/" + upstream + ".git", root], check=True)
        subprocess.run(["git", "-C", root, "checkout", "--detach", revision], check=True)
    assert subprocess.check_output(["git", "-C", root, "rev-parse", "HEAD"], text=True).strip() == revision
    return root

nds = source("libnds", "devkitPro/libnds", "b83ba2aecb782d3540753badde6a5ad7428c5a09")
fat = source("fatfs", "zephyrproject-rtos/fatfs", "4f60a12c58c3de4246857ad87c40239ecd93349b")
for f in ["ff.c", "include/ff.h", "include/ffconf.h", "include/diskio.h"]:
    s = (fat/f).read_text()
    if f == "ff.c":
        s += "\n" + (fat/"option/ffunicode.c").read_text()
    if f.endswith("ffconf.h"):
        for key, val in dict(FF_CODE_PAGE=437, FF_USE_LFN=1, FF_LFN_UNICODE=2, FF_USE_FASTSEEK=1, FF_FS_NORTC=1, FF_FS_MINIMIZE=2).items():
            s, n = re.subn(r"^#define "+key+r"\s+\d+", "#define %s %d" % (key,val), s, flags=re.M)
            assert n == 1
    (out/Path(f).name).write_text(s)
# The game has its own ARM7 service loop. Keep only the removable SD driver,
# without the FIFO dispatcher or the internal storage entry points.
h = (nds/"include/nds/arm7/sdmmc.h").read_text()
(out/"sdmmc.h").write_text(h.replace("#include <nds/ndstypes.h>", """#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef volatile u16 vu16;
typedef volatile u32 vu32;"""))
s = (nds/"source/arm7/sdmmc.twl.c").read_text()
s = (s[s.index("#include <stddef.h>"):s.index("int sdmmc_nand_init()")] +
     s[s.index("int sdmmc_readsectors("):s.index("void sdmmc_get_cid(")] +
     s[s.index("int sdmmc_sd_startup()"):s.index("void sdmmcValueHandler(")] +
     s[s.index("int sdmmc_sdcard_readsectors("):s.index("int sdmmc_nand_readsectors(")])
s = s.replace("while((sdmmc_read16(REG_SDSTATUS1) & TMIO_STAT1_CMD_BUSY));",
              """unsigned remaining=4000000;
    while(sdmmc_read16(REG_SDSTATUS1) & TMIO_STAT1_CMD_BUSY)
        if (!--remaining) { ctx->error=4; return; }""")
s = s.replace("while(1) {", "while(1) { if (!--remaining) { ctx->error=4; return; }")
s = s.replace("u32 temp2 = 0;", "unsigned tries=2000; u32 temp2 = 0;")
s = s.replace("// CMD55", "if (!--tries) return -1; // CMD55")
(out/"sdmmc.c").write_text("""// SD implementation adapted from libnds v1.8.0, source/arm7/sdmmc.twl.c
#include "sdmmc.h"
static void swiDelay(unsigned n) { for(volatile unsigned i=0;i<n;++i){} }
""" + s)
(out/"ready").touch()
