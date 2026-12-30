FEZ DS Builder 1.0.0

Extract the entire ZIP into a new local folder. On Windows choose a short
path such as C:\FEZ. Open FEZ DS Builder and select your installed PC or
Mac copy of FEZ 1.12, or its Content folder. Select a destination on your
computer with at least 4 GiB free and click Build. Leave the builder open.
Preparing the world can take an hour or more. A log is saved beside the
output folder. The game files stay on your machine. No network is needed.

You will get FEZ-DS.nds, FEZ-DSi.nds and SHA256SUMS in a new directory.
For DSi use FEZ-DSi.nds in /roms/ in DSi mode with TWiLight Menu++.
For DS or DS Lite, FEZ-DS.nds requires direct Slot-1 reads and emulation
of 8 KiB EEPROM. Flashcart support varies. Keep your current save files.
The builder never installs to a console or changes your existing saves.

Windows requires 64-bit Windows 10 or 11 with the system tar.exe.
On macOS use the matching Intel or Apple Silicon download. These are
independent homebrew tools without a verified publisher or notarization.
For instructions and source see https://github.com/regularfoot/fez-ds

The bundled tools use local code and an asset-free ARM template.
The user's copy supplies the game data, including the banner and audio.
Keep generated files private. No game assets or playable ROMs are included.
See Licenses for notices and the separate FFmpeg and ndstool source archives.
FFmpeg uses importer_ffmpeg.sh (Windows adds --extra-ldflags=-static).
Windows applies ndstool_win.py to ndstree.cpp for Unicode directories.
ndstool is built separately with deps.sh. Both tools can be replaced under
kit/bin (Contents/Resources/kit/bin inside the macOS app).

Распакуйте весь ZIP в новую папку. Откройте FEZ DS Builder, выберите
установленную FEZ 1.12 или папку Content и укажите папку на компьютере,
где свободно хотя бы 4 ГиБ. Нажмите кнопку сборки. Обработка может
занять больше часа. Для DSi выбирайте FEZ-DSi.nds, для DS и DS Lite
с совместимым картриджем — FEZ-DS.nds. Файлы создаются в новой папке.
