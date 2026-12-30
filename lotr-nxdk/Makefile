# Makefile for Lord of the Rings (jflemer/lotr) -> Original Xbox (nxdk)
#
# Requirements:
#   - nxdk installed and $NXDK_DIR exported (e.g., source ~/nxdk/bin/activate)
#   - Game data files copied into ./data/ (arts.dat, arts.idx, snd.dat, etc.)
#
# Build:
#   make              -> produces bin/default.xbe and LordOfTheRings.iso
#   make clean        -> removes build artifacts

XBE_TITLE = LordOfTheRings
GEN_XISO  = $(XBE_TITLE).iso
NXDK_SDL  = y

SRCS := \
	$(CURDIR)/src/lotr.c \
	$(CURDIR)/compat_nxdk.c \
	$(CURDIR)/liblotr/archive.c \
	$(CURDIR)/liblotr/av.c \
	$(CURDIR)/liblotr/cartoon.c \
	$(CURDIR)/liblotr/character.c \
	$(CURDIR)/liblotr/combat.c \
	$(CURDIR)/liblotr/game.c \
	$(CURDIR)/liblotr/graphics.c \
	$(CURDIR)/liblotr/gui.c \
	$(CURDIR)/liblotr/init.c \
	$(CURDIR)/liblotr/lotr_midi_synth.c \
	$(CURDIR)/liblotr/lotr_nxdk.c \
	$(CURDIR)/liblotr/lotr_xml.c \
	$(CURDIR)/liblotr/map.c \
	$(CURDIR)/liblotr/midi.c \
	$(CURDIR)/liblotr/object.c \
	$(CURDIR)/liblotr/shape.c \
	$(CURDIR)/liblotr/sound.c \
	$(CURDIR)/liblotr/spot.c \
	$(CURDIR)/liblotr/timing.c \
	$(CURDIR)/liblotr/utils.c

# Optional compile-time flags:
#   DEBUG=1     -> enable cheats, spot drawing, wizard mode
#   DEMO=1      -> build for LOTR playable demo data
#   CD=1        -> build for CD version (audio tracks / av.c)
CFLAGS += -DNXDK -D__NXDK__ -I$(CURDIR) -I$(CURDIR)/liblotr
CFLAGS += -O2 -Wall -Wno-unused-function -Wno-unused-variable -Wno-sign-compare

ifdef DEBUG
CFLAGS += -DDEBUG
endif

ifdef DEMO
CFLAGS += -DDEMO=1
endif

ifdef CD
CFLAGS += -DCD_VERSION
endif

OUTPUT_DIR = bin

# Verify NXDK_DIR before including core nxdk rules
ifeq ($(NXDK_DIR),)
$(error NXDK_DIR is not set. Run inside the nxdk environment or export NXDK_DIR=/path/to/nxdk)
endif

include $(NXDK_DIR)/Makefile

# Ensure ./data/* is staged inside $(OUTPUT_DIR)/data/ BEFORE extract-xiso packs $(GEN_XISO)
$(GEN_XISO): copy_data

.PHONY: copy_data
copy_data:
	@mkdir -p $(OUTPUT_DIR)/data
	@if [ -d "$(CURDIR)/data" ]; then \
		cp -rf "$(CURDIR)/data/." "$(OUTPUT_DIR)/data/"; \
		rm -f "$(OUTPUT_DIR)/data/PUT_GAME_DATA_HERE.txt"; \
		echo "[ DATA     ] Staged $(CURDIR)/data -> $(OUTPUT_DIR)/data"; \
	fi
