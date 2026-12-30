<p align="center"><img src="docs/fez-ds.svg" width="460" alt="FEZ DS"></p>

# FEZ DS

Explore the village on the top screen, trace your route on the lower screen and turn the world with the shoulder buttons. FEZ DS is an independent homebrew adaptation for Nintendo DS, DS Lite and DSi.

Use your own copy of FEZ 1.12 to build both cartridges locally. The downloads contain no game assets or playable ROMs.

## What you can play

- Follow the main adventure, return in New Game+ and look for all 64 cubes. Both endings have been exercised with scripted inputs.
- Jump between platforms, turn corners in mid-air and solve perspective puzzles. The lower screen shows the map, inventory and counters. Drag on it to look around without using the D-pad.
- Choose Original or 2× scale, keep three profiles and resume from autosaves. The game retains your progress separately from the safe position used for respawns.
- Hear the local soundtrack and surface-specific footsteps on grass, stone, metal and wood. The port supports up to ten languages across editions. After you receive the glasses in New Game+, press START and then X for first-person view.

## What changes on a handheld

Each screen is 256 × 192 pixels. The port uses prepared views, a limited palette and simplified lighting, skies, water, shadows and particles. World turns use a smaller set of intermediate views. First-person exploration uses sampled positions. Text and scenes are laid out for the smaller displays. Music is prepared locally as mono IMA ADPCM streams with fewer simultaneous layers. Timing and visual detail can differ from the desktop game, especially during turns and cinematics. Performance depends on the scene, hardware and storage.

## Build on your computer

[Mac with Apple silicon](https://github.com/regularfoot/fez-ds/releases/download/v1.0.0/FEZ-DS-Builder-v1.0.0-macOS-Apple-Silicon.zip) · [Mac with Intel](https://github.com/regularfoot/fez-ds/releases/download/v1.0.0/FEZ-DS-Builder-v1.0.0-macOS-Intel.zip) · [Windows 10/11 x64](https://github.com/regularfoot/fez-ds/releases/download/v1.0.0/FEZ-DS-Builder-v1.0.0-Windows-x64.zip) · [Checksums](https://github.com/regularfoot/fez-ds/releases/download/v1.0.0/Builders-SHA256SUMS.txt)

1. Download the ZIP for your computer and extract **the entire folder**. On Windows choose a short path such as `C:\FEZ`. Open **FEZ DS Builder**. These independent builds have no verified publisher or Apple notarization.
2. Select your installed copy of FEZ 1.12 or the folder containing its four PAK files. To use a Mac app, choose the directory containing FEZ.app. Choose a local destination with at least 4 GiB free.
3. Click **Build DS + DSi** and leave the app open. Preparing the world can take an hour or more. The builder checks both files and saves them in a new directory containing `FEZ-DS.nds`, `FEZ-DSi.nds` and `SHA256SUMS`. Rebuilding creates a separate directory. A log is saved beside it.

All conversion runs offline. No Python, SDK or compiler installation is needed. Windows requires the system `tar.exe` with CAB support. You can also [build from source](https://github.com/regularfoot/fez-ds#build-from-your-game), including the option to combine languages from two editions.

| Download | Verification |
| --- | --- |
| Apple silicon | Native macOS. A clean build from FEZ 1.12 through the app produced both verified cartridges. |
| Intel Mac | Tested through Rosetta. The tools rebuilt the village, sound, opening and turns using previously imported data and prepared room geometry. |
| Windows x64 | Tested through Wine with a temporary bsdtar. The tools converted selected resources and built both cartridges using previously converted data, including the music and room geometry. |

Both x64 checks included the app window, packing and cartridge verification. I haven't tested the complete conversion on a native Intel Mac or a Windows PC.

[Which file should I copy?](#choose-a-build)

## Build from your game

These steps are for the source kit. The tested host is macOS. Allow at least 4 GiB of free space on the output volume. Keep the computer online for the initial source downloads. Game data stays local.

1. Install Python 3.11 or later, Git, GNU Make, a C++17 host compiler, bsdtar, FFmpeg and the LZ4 development library. On macOS, use the Command Line Tools and install any missing packages, for example `brew install python ffmpeg lz4`. Set `LZ4_ROOT` to the LZ4 prefix if it is outside the default locations.
2. Put the Arm bare-metal GCC toolchain (including G++, assembler and objcopy) and [ndstool](https://github.com/devkitPro/ndstool) on your PATH. The build uses the `arm-none-eabi-` prefix. The tested tools include GCC 16.2.0 and ndstool 2.3.1.
3. Unpack the source kit. In its directory, run the command below with your FEZ installation, macOS app or Content folder. It needs `Essentials.pak`, `Updates.pak`, `Other.pak` and `Music.pak`. Keep `SoundLevels.sdl` with the game if available. Choose an output folder that does not exist yet.

```sh
python3 install.py "/Applications/FEZ.app" --output "$HOME/FEZ-DS-v1"
cd "$HOME/FEZ-DS-v1"
shasum -a 256 -c SHA256SUMS
```

The installer fetches pinned source revisions, converts and verifies the local data, compiles both release builds, then checks the cartridges. This can take a while, especially when preparing the rooms and audio. The result contains `FEZ-DS.nds`, `FEZ-DSi.nds` and their own `SHA256SUMS`. These hashes depend on the input edition, icon and tools. Keep these files private. To retry after an error, fix the reported input or tool and run the installer again.

Use `python3 install.py --help` for options. You can add `--extra-language "/path/to/another/edition"` for a second local translation or `--icon "/path/to/icon.bin"` to reuse a local FEZ homebrew SMDH icon. The default icon is made from the supplied game. For an offline build, pass `--shared` pointing to a FEZ3DS Git checkout containing the pinned revision and `--deps` pointing to a folder with the pinned `libnds` and `fatfs` Git checkouts listed in [NOTICE.md](NOTICE.md).

## Choose a build

- **DSi** — Copy `FEZ-DSi.nds` to `/roms/FEZ-DSi.nds` on the console’s SD card. Create `/roms/saves/` if needed. Start it in **DSi mode** through TWiLight Menu++. This build uses the extra RAM to cache game data and prepare nearby views.
- **DS and DS Lite** — Use `FEZ-DS.nds`. A flashcart or loader must support direct Slot-1 ROM reads throughout play and emulate an **8 KiB EEPROM**. The game has no DLDI driver. Physical flashcart compatibility is unverified.
- **Continuing a DS save on DSi** — If you started the DS build from the console’s SD card, keep `/roms/FEZ-DS.nds` there and launch it in DSi mode. It keeps the 4 MiB memory layout and its own save slots.

## Saves

On the DSi SD card, keep the exact ROM filenames. Both builds create their save files in `/roms/saves/` as you play.

| Build | Slot 1 | Slot 2 | Slot 3 |
| --- | --- | --- | --- |
| DS | `FEZDS1.SAV` | `FEZDS2.SAV` | `FEZDS3.SAV` |
| DSi | `FezDSi.sav` | `FezDSi2.sav` | `FezDSi3.sav` |

For updates, replace only the `.nds` files. In Slot-1 mode, all three slots share the cartridge’s EEPROM.

## Controls

| Input | Action |
| --- | --- |
| D-pad | Move and climb. Press Up to enter a door or pull up. |
| A / Down + A | Jump / drop through a platform |
| B | Talk, read or go back |
| X | Open chests and use objects |
| L / R | Rotate the world |
| Y / SELECT | Inventory / world map, once unlocked |
| Drag on the lower screen | Look around |
| START | Pause or resume |
| START, then SELECT | Confirm a save and return to the main menu |
| START, then X | Use the glasses after receiving them in New Game+. Press B or X to leave first-person view. |

## Sleep

Close the lid to suspend play. The game turns off both backlights and stops audio. On reopening during normal play, press START to resume. First-person view returns to the side view. Lid sleep and wake still need a hardware check on this release.

## Verification and credits

The release has been exercised in a desktop gameplay harness and with emulation. Earlier development builds were tested on a DSi, including lid sleep and wake. The final build still needs hardware verification. Check the [release notes](RELEASE.md) for coverage and [notices](NOTICE.md) for attribution and dependencies.

FEZ was created by Polytron. This fan project is independent of Polytron and Nintendo. Please do not attach converted content, cartridges or personal save files to public issues.
