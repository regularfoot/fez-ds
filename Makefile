.DEFAULT_GOAL := release
.DELETE_ON_ERROR:
PROFILE ?= release
PORT ?= shared
FEZ_CONTENT ?= game
DATA = build/data16
release: campaign dsi
.PHONY: release

PREFIX ?= arm-none-eabi-
NDSTOOL ?= $(if $(wildcard build/ndstool),build/ndstool,ndstool)
FLAGS = -mcpu=arm946e-s -marm -ffreestanding -fno-builtin -nostdlib -Os -Wall -Wextra -Werror

build:
	mkdir -p build

SOURCE = $(PORT)/source
DS_ROOM = build/player.cpp
# Only the packer uses the complete grid. Reuse it across both builds.
build/wall_grid.inc: tools/wall_grid.py $(SOURCE)/levels.inc $(PORT)/tools/fez_content.py $(PORT)/tools/world.py $(PORT)/tools/prepare_room.py $(DATA)/manifest.f3d | build
	PYTHONPATH="$(PORT)/tools" python3 -B $< "$(FEZ_CONTENT)" $@
$(DS_ROOM): tools/player.py $(SOURCE)/room.cpp $(SOURCE)/solid_caps.inc src/house/footing_ds.hpp build/wall_grid.inc | build
	python3 -B $< $(SOURCE)/room.cpp build/wall_grid.inc $@
HOUSE_INC = -std=c++17 -Isrc/house -I$(SOURCE)
HOUSE_ARM = $(FLAGS) $(HOUSE_INC) -Isrc/house/freestanding -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -fno-strict-aliasing
HOUSE_HEADERS = $(wildcard $(SOURCE)/*.hpp $(SOURCE)/*.inc) src/house/format.hpp
HOUSE_INPUTS = $(DATA)/room.bin $(DATA)/atlas.bin $(DATA)/gomez.bin

build/house-pack: tools/house.cpp tools/paint.hpp $(DS_ROOM) $(HOUSE_HEADERS) | build
	$(CXX) $(HOUSE_INC) -O2 tools/house.cpp $(DS_ROOM) -o $@
build/room.pack: build/house-pack $(HOUSE_INPUTS)
	build/house-pack "$(DATA)" $@ build/house-icon.bmp
build/house-icon.bmp: build/room.pack
	@test -f $@ || build/house-pack "$(DATA)" build/room.pack $@
build/house-player.o: $(DS_ROOM) $(HOUSE_HEADERS) $(wildcard src/house/freestanding/*.h) | build
	$(PREFIX)g++ $(HOUSE_ARM) -c $< -o $@

build/flight.cpp: tools/flight.py $(SOURCE)/adventure.cpp $(SOURCE)/story.cpp | build
	python3 -B $^ $@
VILLAGE_INC = $(HOUSE_INC) -Isrc/village
LZ4_ROOT ?= $(if $(wildcard /opt/homebrew/opt/lz4),/opt/homebrew/opt/lz4,/usr/local)
ROOMS = house3d school kitchen abandoned_a abandoned_b abandoned_c parlor boiler geezer_house

SOURCE_CHECK = PYTHONPATH="$(PORT)/tools" python3 -B tools/village_source.py "$(FEZ_CONTENT)" build/summit.bin

SUMMIT = build/summit.bin

build/summit.bin: tools/village_source.py | build
	$(SOURCE_CHECK)

INSIDE_DATA = $(foreach r,$(ROOMS),$(DATA)/$(r).bin $(DATA)/$(r)-atlas.bin)
STORY_LD = $(if $(filter Darwin,$(shell uname -s)),-Wl$(comma)-dead_strip,-Wl$(comma)--gc-sections)
comma := ,
VILLAGE_HEADERS = src/village/input_ipc.h src/campaign/cover.hpp src/house/angles.inc src/house/freestanding/math.h build/light_tiles.inc $(wildcard src/village/*.inc src/village/*.hpp) src/house/game.hpp src/house/view.hpp src/house/canvas.hpp src/pixel.h src/lcd.h
VILLAGE_STORY = $(addprefix $(SOURCE)/,story.cpp game.cpp adventure.cpp panel.cpp)
build/speaker_names.inc: tools/speaker_names.py $(PORT)/tools/languages.py | build
	PYTHONPATH="$(PORT)/tools" python3 -B $< $@
build/village-pack: tools/village.cpp build/speaker_names.inc tools/turns.hpp tools/journey.hpp tools/neighborhood.hpp tools/stationery.hpp tools/look.hpp tools/facets.hpp tools/lens_cast.hpp tools/lens_edges.hpp tools/lens_outline.hpp $(SOURCE)/horizontal.hpp tools/weather.hpp $(VILLAGE_STORY) tools/paint.hpp $(VILLAGE_HEADERS) $(SOURCE)/npc.inc $(DS_ROOM) $(HOUSE_HEADERS) | build
	$(CXX) $(VILLAGE_INC) -Ibuild -O3 -fno-strict-aliasing -ffunction-sections -I$(LZ4_ROOT)/include tools/village.cpp $(DS_ROOM) $(VILLAGE_STORY) -L$(LZ4_ROOT)/lib -llz4 $(STORY_LD) -o $@
build/world.pack: build/village-pack build/room.pack $(INSIDE_DATA) $(DATA)/perspective.bin $(DATA)/stars.bin $(DATA)/navigation.bin $(DATA)/story.bin $(DATA)/panel.bin $(DATA)/world.bin $(DATA)/world-atlas.bin $(DATA)/gomez.bin $(SUMMIT)
	build/village-pack "$(DATA)" $@ build/room.pack $(SUMMIT)
build/light_tiles.inc: tools/light_tiles.py $(DATA)/navigation.bin | build
	python3 -B $< "$(DATA)/navigation.bin" $@

PROLOGUE_ROOMS = school2d kitchen2d parlor2d geezer2d
build/village.pack: $(DATA)/room.bin $(DATA)/atlas.bin $(foreach r,$(PROLOGUE_ROOMS),$(DATA)/$(r).bin $(DATA)/$(r)-atlas.bin)
build/village.pack build/tower.pack: build/%.pack: build/village-pack $(DATA)/%.bin $(DATA)/%-atlas.bin $(DATA)/story.bin $(DATA)/panel.bin $(DATA)/navigation.bin $(DATA)/gomez.bin $(DATA)/perspective.bin $(DATA)/stars.bin
	build/village-pack "$(DATA)" --extra $*

build/fez-icon.bmp: tools/banner.py | build
	PYTHONPATH="$(PORT)/tools" python3 -B $< "$(FEZ_CONTENT)" $@ $(ICON_SOURCE)

include src/campaign/engine.mk
include src/dsi/port.mk
