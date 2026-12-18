#---------------------------------------------------------------------------------
# gbatime for the Nintendo DS (.nds: DS, DS Lite, DSi, 3DS in DS mode).
# Copyright (c) 2026 halimj. GPL-3.0-or-later with the additional permission
# described in ../NOTICES.md (linking with the Helix MP3 decoder).
#
# The app is the GBA one (../app/src, with GBT_PORT); the DS layer is
# ../app/port (port_time.c: the refresh, sound ring, clock; port_nds.c:
# screen, keys, lid, sound, SD card). Stack: BlocksDS (libnds). FatFs is the
# GBA build's (gbaSD), on the flashcart's DLDI driver or the DSi SD slot.
# Build from this folder:  make   (output: gbatime.nds; never committed)
# With Docker:  docker run --rm -v "$PWD/..":/src -w /src/nds skylyrac/blocksds:slim-latest make
#---------------------------------------------------------------------------------
BLOCKSDS            ?= /opt/blocksds/core
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
PREFIX   := $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-
CC       := $(PREFIX)gcc
OBJCOPY  := $(PREFIX)objcopy
OBJDUMP  := $(PREFIX)objdump

NAME     := gbatime
VERSION  := 40.0
BUILD    := build
R        := ..
A        := $(R)/app
HELIX    := $(A)/vendor/libhelix/src/libhelix-mp3

ARCH     := -marm -mcpu=arm946e-s+nofp
SPECS    := $(BLOCKSDS)/sys/crts/ds_arm9.specs
DEFS     := -D__NDS__ -D__BLOCKSDS__ -DARM9 -DGBT_PORT -DNDEBUG -DGBA_FIXED_C -DUSE_MONO_ARM -DUSE_POLYPHASE_ARM -DUSE_DCT32_ARM $(EXTRA_DEFS)
INCLUDE  := -I$(A)/port -I$(A)/src -I$(R)/gbasd/fatfs -I$(R)/gbasd/include \
            -I$(HELIX) -I$(HELIX)/.. -I$(A)/vendor/superfw_font -I$(BLOCKSDS)/libs/libnds/include
CFLAGS   := -O2 -g0 -std=gnu11 -ffunction-sections -fdata-sections -fwrapv -fno-strict-aliasing -w \
            $(ARCH) $(DEFS) $(INCLUDE) -specs=$(SPECS)
# (the built-in music: ../app/data/ds, the same pieces at 48 kbps, 32 kHz,
# so the program fits the DS's 4 MB; tools/make_music.py --ds)
ASFLAGS  := $(ARCH) $(DEFS) $(INCLUDE) -Wa,-I$(A)/vendor/superfw_font -Wa,-I$(A)/data/ds
LDFLAGS  := $(ARCH) -L$(BLOCKSDS)/libs/libnds/lib -Wl,-Map,$(BUILD)/$(NAME).map -Wl,--gc-sections \
            -Wl,--start-group -lnds9 -lc -Wl,--end-group -specs=$(SPECS)
ARM7ELF  := $(BLOCKSDS)/sys/arm7/main_core/arm7_minimal.elf

# The GBA build's sources, less its sound output, card drivers, cart clock,
# IWRAM overlays, start code and C library (app/port stands in).
NOT      := audio diskio runtime iwov rtc mp3_copy
SRC_C    := $(filter-out $(addprefix $(A)/src/,$(addsuffix .c,$(NOT))),$(wildcard $(A)/src/*.c)) \
            $(R)/gbasd/fatfs/ff.c $(R)/gbasd/fatfs/ffunicode.c $(R)/gbasd/fatfs/alloc_hint.c $(R)/gbasd/fatfs/exfat_repair.c \
            $(wildcard $(HELIX)/*.c) $(A)/port/port_time.c $(A)/port/port_nds.c
SRC_S    := $(A)/src/fonts.S $(A)/src/default_alarm.S $(wildcard $(HELIX)/*.S)

obj = $(BUILD)/$(subst /,_,$(subst ../,,$(basename $(1)))).o
OFILES   := $(foreach f,$(SRC_C) $(SRC_S),$(call obj,$(f)))

.PHONY: all clean
all: $(NAME).nds

$(BUILD):
	@mkdir -p $@

define c_rule
$(call obj,$(1)): $(1) | $(BUILD)
	$(CC) $(CFLAGS) -c $(1) -o $$@ && sh sections.sh $(OBJCOPY) $(OBJDUMP) $$@
endef
define s_rule
$(call obj,$(1)): $(1) | $(BUILD)
	$(CC) $(ASFLAGS) -x assembler-with-cpp -c $(1) -o $$@ && sh sections.sh $(OBJCOPY) $(OBJDUMP) $$@
endef
$(foreach f,$(SRC_C),$(eval $(call c_rule,$(f))))
$(foreach f,$(SRC_S),$(eval $(call s_rule,$(f))))

$(BUILD)/$(NAME).elf: $(OFILES)
	$(CC) -o $@ $(OFILES) $(LDFLAGS)

$(NAME).nds: $(BUILD)/$(NAME).elf icon.bmp
	$(BLOCKSDS)/tools/ndstool/ndstool -c $@ -7 $(ARM7ELF) -9 $< -b icon.bmp "gbatime $(VERSION);An alarm clock;halimj.itch.io"

clean:
	rm -rf $(BUILD) $(NAME).nds
