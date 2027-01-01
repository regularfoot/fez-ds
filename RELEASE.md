# FEZ DS v1.0.1

## Changes

- World turns read fewer blocks from storage. In eight test scenes the host harness recorded 782 → 590 read requests on DS and 198 → 154 on DSi. All 2,560 rendered frames matched the baseline. Actual frame rates depend on the console and storage.
- Chest openings now use 24 camera angles per orbit instead of 12, with the same timing. Keys, maps, cubes, anti-cubes and artifacts rise from the chest.
- Restored the pickup display for whole cubes, anti-cubes and heart pieces, and the colored beams at warp gates. Improved visibility checks in first-person mode.
- SD launch supports nested folders, spaces and Unicode names when the launcher supplies the ROM path.

## Downloads and installation

[Mac with Apple silicon](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/FEZ-DS-Builder-v1.0.1-macOS-Apple-Silicon.zip) · [Mac with Intel](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/FEZ-DS-Builder-v1.0.1-macOS-Intel.zip) · [Windows 10/11 x64](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/FEZ-DS-Builder-v1.0.1-Windows-x64.zip) · [Checksums](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/Builders-SHA256SUMS.txt)

[Source kit](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/fez-ds-v1.0.1.zip) · [SHA-256](https://github.com/regularfoot/fez-ds/releases/download/v1.0.1/SHA256SUMS)

Extract the entire builder ZIP. Open FEZ DS Builder, select your own FEZ 1.12 installation and a local destination with at least 4 GiB free, then click **Build DS + DSi**. The first conversion can take an hour or more. No FEZ assets or playable ROMs are included.

For DS or DS Lite, use FEZ-DS.nds with compatible Slot-1 hardware. For DSi, use FEZ-DSi.nds in DSi mode with TWiLight Menu++. On SD, use /roms/ if the launcher does not pass the path. Create /roms/saves/ if needed. To update, replace only the .nds file for your current build. DS and DSi keep separate saves. [Setup and controls](https://github.com/regularfoot/fez-ds/blob/v1.0.1/README.md)

## Verification

The maintainer playtested the update on a console. The test harness checked all 25 chests, reward counts, save reloads, gate transitions and SD paths in both profiles. Repacking the updated templates with previously converted local data reproduced both hardware test ROMs byte for byte. No new full campaign or timed hardware benchmark was run for this patch.

Both macOS apps passed the window and cartridge packaging checks, on Apple silicon natively and Intel via Rosetta. The Windows archive uses the same verified game templates. Its executable and conversion tools match the previous Wine-tested package byte for byte. The updated Windows package has not been run on Windows or Wine.
