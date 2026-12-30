# Credits and third-party notices

FEZ DS is independent homebrew by regularfoot. Polytron and the original FEZ team created the game. FEZ and its content belong to their respective rights holders. This project has no affiliation with or endorsement from Polytron or Nintendo. No license to distribute game content is granted. Please keep cartridges, converted assets and saved games private.

No open-source license has been selected for the port code. Third-party components retain their own licenses. The installer uses the following source revisions.

| Project | Revision | Use |
| --- | --- | --- |
| [FEZ3DS](https://github.com/regularfoot/fez-3ds/tree/842b51b9c937249f9d540b28922fdfeeac8e957f) | `842b51b9c937249f9d540b28922fdfeeac8e957f` | Shared port code, local asset readers and route checks. See its [notice](https://github.com/regularfoot/fez-3ds/blob/842b51b9c937249f9d540b28922fdfeeac8e957f/NOTICE.md). |
| [libnds](https://github.com/devkitPro/libnds/tree/b83ba2aecb782d3540753badde6a5ad7428c5a09) | `b83ba2aecb782d3540753badde6a5ad7428c5a09` | Removable SD support. The installer extracts and modifies a subset of the driver for the port's ARM7 service and adds bounded waits. |
| [FatFs](https://github.com/zephyrproject-rtos/fatfs/tree/4f60a12c58c3de4246857ad87c40239ecd93349b) | `4f60a12c58c3de4246857ad87c40239ecd93349b` | FAT filesystem support with a project-specific configuration. |

The Arm GNU Toolchain, ndstool, Git, Make, FFmpeg, bsdtar and LZ4 are installed separately. DeSmuME was used during testing.

## libnds

```text
  Copyright (C) 2005 - 2008
   Michael Noland (joat)
   Jason Rogers (dovoto)
   Dave Murpy (WinterMute)

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any
  damages arising from the use of this software.

  Permission is granted to anyone to use this software for any
  purpose, including commercial applications, and to alter it and
  redistribute it freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you
     must not claim that you wrote the original software. If you use
     this software in a product, an acknowledgment in the product
     documentation would be appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and
     must not be misrepresented as being the original software.
  3. This notice may not be removed or altered from any source
     distribution.

```

## FatFs

```text
/*----------------------------------------------------------------------------/
/  FatFs - Generic FAT Filesystem Module  R0.16 w/patch 2                     /
/-----------------------------------------------------------------------------/
/
/ Copyright (C) 2025, ChaN, all right reserved.
/
/ FatFs module is an open source software. Redistribution and use of FatFs in
/ source and binary forms, with or without modification, are permitted provided
/ that the following condition is met:
/
/ 1. Redistributions of source code must retain the above copyright notice,
/    this condition and the following disclaimer.
/
/ This software is provided by the copyright holder and contributors "AS IS"
/ and any warranties related to this software are DISCLAIMED.
/ The copyright owner or contributors be NOT LIABLE for any damages caused
/ by use of this software.
/
/----------------------------------------------------------------------------*/
```
