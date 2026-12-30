CAMP = build/campaign
CSRC = src/campaign
CINC = -I$(CAMP) -I$(CSRC) -Isrc/village
CFLAGS = $(CINC) -I$(CSRC)/lib $(HOUSE_ARM) -Wno-unused-parameter -fno-threadsafe-statics -fno-use-cxa-atexit
CUNITS = room game story adventure warp elders state
CEngine = $(CUNITS:%=$(CAMP)/%.o)
$(CAMP):
	mkdir -p $@
$(CAMP)/room.hpp: tools/campaign_engine.py $(CSRC)/order.inc $(CSRC)/rows.inc $(CSRC)/windows.inc $(CSRC)/lifts.inc $(CSRC)/sockets.inc $(DS_ROOM) $(wildcard $(SOURCE)/*.hpp $(SOURCE)/*.inc) $(foreach u,$(CUNITS),$(wildcard $(SOURCE)/$(u).cpp)) $(SOURCE)/save.cpp | $(CAMP)
	python3 $< $(SOURCE) $(CAMP) $(DS_ROOM)
# Story, warp and ceremony code shares the 512 KiB overlay with
# rendering. Keep the movement and rendering loops in ARM mode.
$(CAMP)/adventure.o $(CAMP)/warp.o $(CAMP)/story.o $(CAMP)/elders.o $(CAMP)/state.o: CFLAGS += -mthumb
$(CAMP)/adventure.o $(CAMP)/warp.o $(CAMP)/story.o $(CAMP)/elders.o $(CAMP)/state.o: $(CSRC)/engine.mk
$(CEngine): $(CAMP)/%.o: $(CAMP)/room.hpp $(wildcard $(CSRC)/lib/*.h $(CSRC)/lib/sys/*.h)
	$(PREFIX)g++ $(CFLAGS) -c $(CAMP)/$*.cpp -o $@
campaign-engine: $(CEngine)
.PHONY: campaign-engine
$(CAMP)/export: tools/campaign.cpp tools/campaign_turns.hpp $(CSRC)/arc_bank.hpp tools/rifts_ds.hpp $(CSRC)/rift_page.hpp tools/gate_ds.hpp $(CSRC)/gate_sheet.hpp $(SOURCE)/portals.hpp tools/island_ds.hpp $(CSRC)/island.hpp $(SOURCE)/vistas.hpp tools/cascade_ds.hpp tools/sky_ds.hpp tools/quantum_ds.hpp $(SOURCE)/quantum.hpp tools/stationery.hpp $(SOURCE)/collectible.hpp $(SOURCE)/starfield.hpp tools/facets.hpp $(SOURCE)/horizontal.hpp tools/lens_cast.hpp tools/lens_edges.hpp tools/lens_outline.hpp tools/lens_mask.hpp tools/sight.hpp tools/priority.hpp tools/lens_planes.hpp tools/atlas_pages.hpp $(CSRC)/cover.hpp tools/scope.hpp tools/paint.hpp src/campaign/catalog.hpp $(DS_ROOM) $(SOURCE)/story.cpp $(SOURCE)/panel.cpp $(SOURCE)/levels.inc | $(CAMP)
	$(CXX) $(HOUSE_INC) -I$(CSRC) -I$(LZ4_ROOT)/include -O3 -fno-strict-aliasing -ffunction-sections tools/campaign.cpp $(DS_ROOM) $(SOURCE)/story.cpp $(SOURCE)/panel.cpp -L$(LZ4_ROOT)/lib -llz4 $(STORY_LD) -o $@
$(CAMP)/lens.bin: tools/lens_source.py tools/lens_rows.py $(CAMP)/export $(CAMP)/lens-walk.bin $(PORT)/tools/world.py $(PORT)/tools/levels.py $(PORT)/tools/lighting.py $(PORT)/tools/mechanisms.py $(PORT)/tools/prepare_room.py $(DATA)/manifest.f3d $(wildcard $(DATA)/[a-z]*.bin) | $(CAMP)
	PYTHONPATH="$(PORT)/tools" python3 -B $< "$(FEZ_CONTENT)" $@ $(CAMP)/export "$(DATA)" $(CAMP)/lens-walk.bin
$(CAMP)/places.bin: $(CAMP)/export $(CAMP)/lens.bin $(wildcard $(DATA)/[a-z]*.bin)
	$< "$(DATA)" $@ $(CAMP)/lens.bin $(CAMP)/lens-walk.bin
ROTATING = $(CAMP)/smooth/places.bin
$(ROTATING): $(CAMP)/export $(CAMP)/places.bin
	mkdir -p $(dir $@)
	$(CAMP)/export --turns "$(DATA)" $(CAMP)/places.bin $@.tmp
	mv $@.tmp $@

# Recompile the reference recorder in the DS build directory. A recording
# produced by an older simulation may diverge well before the first gate.
CREF = $(DS_ROOM) $(addprefix $(SOURCE)/,$(addsuffix .cpp,panel story game elders warp flow save menu)) $(CAMP)/reference/adventure.cpp $(wildcard $(SOURCE)/language.cpp)
# Replay the matching donor route directly from the imported files. The
# visibility bake must precede places.bin and cannot use a DS cartridge yet.
LENS_ROUTE = $(CAMP)/lens-trail.bin
$(CAMP)/lens-route.txt: tests/lens_route.py tests/routes_ds.py tests/controls.txt tests/controls_legacy.txt $(PORT)/tests/routes.py $(wildcard $(PORT)/tests/*.txt $(PORT)/tests/atlas/*.txt) | $(CAMP)
	python3 -B $< "$(PORT)/tests" $@
$(CAMP)/lens-route.bin: $(CAMP)/recorder $(CAMP)/lens-route.txt $(DATA)/manifest.f3d $(wildcard $(DATA)/[a-z]*.bin)
	$< "$(DATA)" "$(CAMP)/lens-route.txt" $@.tmp >$(CAMP)/lens-route.log
	mv $@.tmp $@
	mv $@.tmp.txt $@.txt
$(CAMP)/lens-walk: tools/lens_walk.cpp tools/lens_path.hpp $(SOURCE)/input_tape.hpp $(PORT)/tests/world_fixture.hpp $(PORT)/tests/approach.hpp $(PORT)/tests/pad.hpp $(CREF) $(HOUSE_HEADERS)
	$(CXX) $(HOUSE_INC) -I$(PORT)/tests -O2 -ffp-contract=off $< $(CREF) -o $@
$(CAMP)/lens-trail.bin: $(CAMP)/lens-walk $(CAMP)/lens-route.bin
	$< "$(DATA)" $@.tmp $(CAMP)/lens-route.bin --trail
	mv $@.tmp $@
$(CAMP)/lens-walk.bin: $(CAMP)/lens-walk $(DATA)/manifest.f3d $(wildcard $(DATA)/[a-z]*.bin) $(LENS_ROUTE)
	$< "$(DATA)" $@ $(LENS_ROUTE)
# The reference recorder must keep the original collision and socket
# sweeps. Only the DS replay uses the accelerated generated versions.
$(CAMP)/reference/adventure.cpp: $(SOURCE)/adventure.cpp $(SOURCE)/blocks.inc tools/campaign_engine.py
	mkdir -p $(@D)
	cp $(SOURCE)/blocks.inc $(@D)/
	cp $(SOURCE)/adventure.cpp $@
$(CAMP)/recorder: $(PORT)/tests/travel_test.cpp $(wildcard $(PORT)/tests/*.hpp) $(CREF) $(HOUSE_HEADERS) | $(CAMP)
	$(CXX) $(HOUSE_INC) -O2 -ffp-contract=off $< $(CREF) -o $@

CFILES = src/village/calendar.h src/village/music.h $(wildcard $(CSRC)/*.hpp $(CSRC)/*.inc) $(VILLAGE_HEADERS)
$(CAMP)/game.bin: $(CEngine) $(CSRC)/start.s $(CSRC)/main.cpp $(CSRC)/lib.cpp $(CSRC)/overlay.ld $(CFILES)
	$(PREFIX)g++ $(CFLAGS) $(WAKEFLAGS) -O2 -DFEZ_FULL -DFEZ_DS_MEDIA -Wl,--gc-sections -T $(CSRC)/overlay.ld $(CSRC)/start.s $(CSRC)/lib.cpp $(CSRC)/main.cpp $(CEngine) -lgcc -o $(CAMP)/game.elf
	$(PREFIX)objcopy -O binary $(CAMP)/game.elf $@
# The diagnostic font must work before either filesystem can be read.
$(CAMP)/loading: tools/loading.cpp src/village/loading.hpp src/village/layout.hpp $(HOUSE_HEADERS) | $(CAMP)
	$(CXX) $(VILLAGE_INC) -O2 $< -o $@
$(CAMP)/loading.bin: $(CAMP)/loading build/world.pack
	$< build/world.pack $@.tmp
	mv $@.tmp $@
$(CAMP)/launcher.o: src/village/launcher.s $(CAMP)/loading.bin build/world.pack
	$(PREFIX)as -mcpu=arm946e-s --defsym world_bytes=$$(wc -c < build/world.pack | tr -d ' ') $< -o $@
$(CAMP)/effects.bin: tools/effects.py src/village/effects.inc src/village/step_samples.inc $(CSRC)/effects.inc $(SOURCE)/sounds.inc | $(CAMP)
	PYTHONPATH="$(PORT)/tools" python3 -B $< "$(FEZ_CONTENT)" $@ $(CSRC)/effects.inc
# Render the original local audio player off-device. Nothing is written to
# the donor project and the output cartridge needs no separate audio files.
build/music:
	mkdir -p $@
build/music/player: tools/music.cpp $(SOURCE)/mixer.cpp $(SOURCE)/score.inc $(HOUSE_HEADERS) | build/music
	$(CXX) $(HOUSE_INC) -O3 $< $(SOURCE)/mixer.cpp -o $@
$(CAMP)/music.bin: tools/music.py build/music/player $(DATA)/audio.bin | $(CAMP)
	PYTHONPATH="$(PORT)/tools" python3 -B $< build/music/player $(DATA)/audio.bin $@.tmp
	mv $@.tmp $@

$(CAMP)/turns.bin: build/village-pack build/world.pack build/tower.pack | $(CAMP)
	build/village-pack "$(DATA)" --turns build/world.pack $@.tmp
	mv $@.tmp $@
CART_DATA = build/village.pack build/tower.pack $(CAMP)/effects.bin $(CAMP)/game.bin $(ROTATING) $(CAMP)/opening.bin $(CAMP)/music.bin build/world.pack $(CAMP)/turns.bin
Fez.nds: $(CAMP)/boot.elf $(CAMP)/service.elf build/fez-icon.bmp $(CART_DATA) tools/cartridge.py
	python3 -B tools/cartridge.py --pack "$@" $(CART_DATA) -- $(NDSTOOL) -9 $(CAMP)/boot.elf -7 $(CAMP)/service.elf -h 0x4000 -g FZDC 00 FEZCAMPAIGN -b build/fez-icon.bmp "FEZ - DS;Slot-1 / DSi SD;Nintendo DS / DS Lite"
campaign: Fez.nds
.PHONY: campaign
$(CAMP)/title_ds.hpp: tools/title_ds.py $(SOURCE)/title_mesh.hpp | $(CAMP)
	python3 -B $< "$(SOURCE)/title_mesh.hpp" $@
$(CAMP)/opening: tools/opening.cpp tools/counter_art.hpp $(CAMP)/title_ds.hpp $(SOURCE)/branding.hpp $(SOURCE)/title_animation.hpp src/village/opening.hpp $(SOURCE)/menu.cpp $(SOURCE)/room.cpp $(SOURCE)/panel.cpp $(HOUSE_HEADERS) | $(CAMP)
	$(CXX) $(VILLAGE_INC) -I$(CAMP) -O3 -ffunction-sections $< $(SOURCE)/room.cpp $(SOURCE)/panel.cpp $(SOURCE)/menu.cpp $(STORY_LD) -o $@
$(CAMP)/boot.rgba: tools/reboot.py | $(CAMP)
	PYTHONPATH="$(PORT)/tools" python3 -B $< "$(FEZ_CONTENT)" $@
$(CAMP)/film_step.inc: tools/film_step.py $(SOURCE)/finale.inc | $(CAMP)
	python3 $< $(SOURCE)/finale.inc $@
$(CAMP)/film: tools/film.cpp $(CAMP)/film_step.inc $(SOURCE)/endfilm.hpp src/village/opening.hpp src/village/movie.hpp
	$(CXX) $(VILLAGE_INC) -I$(CAMP) -I$(LZ4_ROOT)/include -O3 -ffp-contract=off $< -L$(LZ4_ROOT)/lib -llz4 -o $@
$(CAMP)/film.bin: $(CAMP)/film $(DATA)/noise.bin
	$< $@.tmp "$(DATA)/noise.bin"
	mv $@.tmp $@
$(CAMP)/opening.bin: $(CAMP)/splash.bin $(CAMP)/film.bin $(CAMP)/cards.bin
	cat $^ >$@
$(CAMP)/splash.bin: $(CAMP)/opening $(DATA)/panel.bin $(CAMP)/boot.rgba
	$< "$(DATA)/panel.bin" $@.tmp $(CAMP)/boot.rgba
	mv $@.tmp $@

$(CAMP)/cards: tools/cards.cpp tools/counter_art.hpp tools/lcd_text.hpp $(SOURCE)/reading_font.hpp tools/handheld.hpp src/village/zoom.hpp src/village/panels.hpp $(SOURCE)/language.cpp tools/paint.hpp src/village/cards.hpp $(SOURCE)/menu.cpp $(SOURCE)/panel.cpp $(SOURCE)/flow.cpp $(SOURCE)/adventure.cpp $(SOURCE)/story.cpp $(HOUSE_HEADERS) | $(CAMP)
	$(CXX) $(VILLAGE_INC) -O2 -I$(LZ4_ROOT)/include -ffunction-sections $< $(SOURCE)/language.cpp $(SOURCE)/story.cpp $(SOURCE)/flow.cpp $(SOURCE)/adventure.cpp $(SOURCE)/room.cpp -L$(LZ4_ROOT)/lib -llz4 $(STORY_LD) -o $@
$(CAMP)/cards.bin: $(CAMP)/cards $(DATA)/world.bin $(DATA)/world-atlas.bin $(DATA)/gomez.bin $(DATA)/story.bin $(DATA)/panel.bin $(DATA)/navigation.bin $(DATA)/languages.bin
	$< "$(DATA)" $@ "$(DATA)/languages.bin"
campaign-cards: $(CAMP)/cards.bin
	$(CAMP)/cards "$(DATA)" $< "$(DATA)/languages.bin" --verify
.PHONY: campaign-cards
