# FEZ DS v1.0.0

A two-screen homebrew adaptation for DS, DS Lite and DSi. Turn the world with L and R, jump between platforms, and keep the route and inventory on the lower screen. Touch and drag to look around. The port supports three save slots, Original and 2× scale, New Game+, both endings and the 64-cube route. Grass, stone, metal and wood each have six footstep variations.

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

## Download and install

Download **fez-ds-v1.0.0.zip** and **SHA256SUMS**. The ZIP contains the source and local installer. Supply your own FEZ 1.12 installation. All game data, including the banner art, is processed locally. No game files or playable cartridges are distributed.

On macOS, install the [build requirements](https://github.com/regularfoot/fez-ds/blob/v1.0.0/README.md#build-from-your-game), then run these commands in the download directory. Change the FEZ path to match your installation.

```sh
shasum -a 256 -c SHA256SUMS
unzip fez-ds-v1.0.0.zip
cd fez-ds-v1.0.0
python3 install.py "/Applications/FEZ.app" --output "$HOME/FEZ-DS-v1"
```

- **DSi** — Put the locally generated `FEZ-DSi.nds` in `/roms/`, create `/roms/saves/` if needed and run in DSi mode from TWiLight Menu++. This build uses extra memory for caching.
- **DS / DS Lite** — Use `FEZ-DS.nds` with a loader supporting direct Slot-1 reads and 8 KiB EEPROM emulation. There is no DLDI driver. Physical flashcart compatibility is unverified.
- **Updating** — Keep the same filename and build to retain your slots. Replace only the cartridge file. The two builds use separate saves on the internal SD card.

## What to expect

The DS screens run at 256 × 192. Lighting, water, shadows and effects have been simplified. Rotation uses prepared views, first-person movement uses sampled viewpoints and music uses mono streams. Performance varies with scene and storage. Expect differences from the desktop game.

Scripted testing covered the 32-cube ending, New Game+, 64 cubes, the second ending and cold reloads. Emulator checks used a virtual storage interface. Earlier development builds were tested on a DSi, including lid sleep and wake. **The final builds still need verification on physical hardware**, especially launching, saving and waking after a long sleep.

See the [README](https://github.com/regularfoot/fez-ds/blob/v1.0.0/README.md) for controls, filenames, local conversion and limitations. Please keep generated game files and personal saves private.
