DSI = build/dsi
DPORT = src/dsi
# WAKE_DIAG=1 enables the isolated wake trace. Rebuild both processors
# on a mode change without having to discard the room or audio packs.
# wake.mode invalidates both ARM binaries whenever the build profile changes.
PROFILE ?= debug
ifeq ($(PROFILE),release)
WAKEFLAGS := -DFEZ_RETAIL
else ifeq ($(PROFILE),debug)
WAKEFLAGS = $(if $(filter 1,$(WAKE_DIAG)),-DFEZ_WAKE_DIAG)
else
$(error PROFILE must be debug or release)
endif
.PHONY: wake-mode-check
$(DSI)/wake.mode: wake-mode-check | $(DSI)
	@if test ! -f $@ || test "$$(cat $@)" != "$(WAKEFLAGS)"; then printf '%s\n' '$(WAKEFLAGS)' >$@; fi
DHEADERS = $(DPORT)/wake_trace.h $(DSI)/wake.mode $(DPORT)/pm_bus.h src/village/input_ipc.h $(DPORT)/power.h src/lcd.h $(DPORT)/extra.hpp $(DPORT)/perf.h $(DPORT)/port.hpp $(DPORT)/mailbox.h
DROM = build/village.pack build/tower.pack $(CAMP)/effects.bin $(DSI)/game.bin $(ROTATING) $(CAMP)/opening.bin $(CAMP)/music.bin build/world.pack $(CAMP)/turns.bin
DSRC = $(DPORT)/perf.c $(DPORT)/storage.c $(DPORT)/disk.c $(DPORT)/string.c src/village/sound7.c
DOPT = -I$(DSI)/vendor -DFS_FATFS_WINDOW_ALIGNMENT=4
$(DSI):
	mkdir -p $@
$(DSI)/vendor/ready: tools/dsi_deps.py | $(DSI)
	python3 -B $< $(DSI)/vendor $(DSI_DEPS)
DSMEDIA = -DFEZ_DS_MEDIA -Wl,--defsym,ds_media=1
LAUNCHER_FLAGS = $(WAKEFLAGS) $(HOUSE_ARM) -I$(CSRC) $(if $(filter $(CAMP)/%,$@),$(DSMEDIA),-DFEZ_DSI) -DFEZ_FULL -DFEZ_LAUNCHER -O2 -Wstack-usage=30720
# Compile just the launcher with the release options. Keep the report
# optional so host-only tests can run without an ARM cross compiler.
launcher-stack-test: $(CAMP)/launcher-stack.ci $(DSI)/launcher-stack.ci
	python3 -B tests/launcher_stack.py $^
.PHONY: launcher-stack-test
$(CAMP)/launcher-stack.ci $(DSI)/launcher-stack.ci: src/village/main.cpp $(CAMP)/room.hpp $(DHEADERS) $(CFILES) $(DPORT)/port.mk | $(DSI)
	$(PREFIX)g++ $(LAUNCHER_FLAGS) -fcallgraph-info=su -c $< -o $(@:.ci=.o)
$(CAMP)/game.bin: $(DHEADERS)
$(CAMP)/service.elf $(DSI)/service.elf: $(DSI)/vendor/ready $(DSRC) $(DHEADERS) $(DPORT)/start.S $(DPORT)/service.ld $(DPORT)/string.h src/village/panel7.h src/village/lid7.h src/village/calendar.h src/village/music.h src/village/music7.h
	$(PREFIX)gcc -mcpu=arm7tdmi -marm -ffreestanding -fno-builtin -nostdlib -Os -ffunction-sections -fdata-sections -DFEZ_DSI $(if $(filter $(CAMP)/%,$@),$(DSMEDIA)) -DARM7 $(WAKEFLAGS) $(DOPT) -I$(DPORT) -T $(DPORT)/service.ld -Wl,--gc-sections $(DPORT)/start.S $(DSRC) $(DSI)/vendor/ff.c $(DSI)/vendor/sdmmc.c -lgcc -o $@
$(CAMP)/boot.elf $(DSI)/boot.elf: $(DPORT)/boot.ld $(DPORT)/start.S $(DHEADERS) src/village/main.cpp build/flight.cpp $(CAMP)/launcher.o $(CFILES) src/house/runtime.cpp build/world.pack build/room.pack build/house-player.o | $(DSI)
	$(PREFIX)g++ $(LAUNCHER_FLAGS) -Wl,--gc-sections -T $(DPORT)/boot.ld $(DPORT)/start.S $(CAMP)/launcher.o src/village/main.cpp build/flight.cpp src/house/runtime.cpp build/house-player.o -lgcc -o $@
$(DSI)/game.bin: $(CEngine) $(CSRC)/start.s $(CSRC)/main.cpp $(CSRC)/lib.cpp $(CSRC)/overlay.ld $(CFILES) $(DHEADERS) | $(DSI)
	$(PREFIX)g++ $(CFLAGS) $(WAKEFLAGS) -O2 -DFEZ_DSI -DFEZ_FULL -Wl,--gc-sections -T $(CSRC)/overlay.ld $(CSRC)/start.s $(CSRC)/lib.cpp $(CSRC)/main.cpp $(CEngine) -lgcc -o $(DSI)/game.elf
	$(PREFIX)objcopy -O binary $(DSI)/game.elf $@
$(DSI)/Fez.nds: $(DSI)/boot.elf $(DSI)/service.elf build/fez-icon.bmp $(DROM) tools/cartridge.py
	python3 -B tools/cartridge.py --pack "$@" $(DROM) -- $(NDSTOOL) -9 $(DSI)/boot.elf -7 $(DSI)/service.elf -h 0x4000 -g FZDI 00 FEZDSI -b build/fez-icon.bmp "FEZ - DSi;SD Card;Nintendo DSi"
dsi: $(DSI)/Fez.nds
.PHONY: dsi
$(DSI)/storage-test: tests/dsi_storage.c $(DPORT)/wake_trace.h $(DSI)/wake.mode $(DPORT)/perf.c $(DPORT)/perf.h $(DPORT)/storage.c $(DPORT)/mailbox.h $(DSI)/vendor/ready
	mkdir -p $(DSI)/host
	cp $(DSI)/vendor/ff.h $(DSI)/vendor/diskio.h $(DSI)/vendor/ff.c $(DSI)/host/
	sed -E 's/^#define FF_FS_MINIMIZE .*/#define FF_FS_MINIMIZE 0/;s/^#define FF_USE_MKFS[[:space:]]+.*/#define FF_USE_MKFS 1/' $(DSI)/vendor/ffconf.h >$(DSI)/host/ffconf.h
	$(CC) -std=c11 -O2 -Wall -fsanitize=address,undefined -DSTORAGE_TEST $(WAKEFLAGS) -DFS_FATFS_WINDOW_ALIGNMENT=4 -I$(DSI)/host $< $(DPORT)/storage.c $(DPORT)/perf.c $(DSI)/host/ff.c -o $@
$(DSI)/ds-storage-test: tests/dsi_storage.c $(DSI)/storage-test
	$(CC) -std=c11 -O2 -Wall -fsanitize=address,undefined -DSTORAGE_TEST $(WAKEFLAGS) -DFEZ_DS_MEDIA -DFS_FATFS_WINDOW_ALIGNMENT=4 -I$(DSI)/host $< $(DPORT)/storage.c $(DPORT)/perf.c $(DSI)/host/ff.c -o $@
dsi-test: $(DSI)/storage-test $(DSI)/Fez.nds
	$^
ds-sd-test: $(DSI)/ds-storage-test Fez.nds
	$^
.PHONY: dsi-test ds-sd-test

