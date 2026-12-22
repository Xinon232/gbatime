#---------------------------------------------------------------------------------
# gbatime for the Nintendo 3DS (.3dsx for the Homebrew Launcher; .cia for the
# HOME Menu). Copyright (c) 2026 halimj. GPL-3.0-or-later.
#
# The app is the GBA one (../app/src, with GBT_PORT); the 3DS layer is
# ../app/port (port_time.c: the refresh, sound ring, clock; port_3ds.c:
# screen, keys, lid, sound; ff_3ds.c: the SD card through the system).
# devkitARM + libctru.
# Build from this folder:  make   (output: gbatime.3dsx; never committed)
# The .cia:  make cia   needs bannertool and makerom: BANNERTOOL=... MAKEROM=...
# With Docker:  docker run --rm -v "$PWD/..":/src -w /src/3ds devkitpro/devkitarm make
#---------------------------------------------------------------------------------
DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
PREFIX    := $(DEVKITARM)/bin/arm-none-eabi-
CC        := $(PREFIX)gcc
OBJCOPY   := $(PREFIX)objcopy
OBJDUMP   := $(PREFIX)objdump
TOOLS     := $(DEVKITPRO)/tools/bin
CTRU      := $(DEVKITPRO)/libctru

NAME      := gbatime
VERSION   := 40.0
BUILD     := build
R         := ..
A         := $(R)/app
GBMP3     := $(A)/vendor/gbmp3

ARCH      := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -marm
DEFS      := -D__3DS__ -DGBT_PORT -DNDEBUG -DGBMP3_PORT $(EXTRA_DEFS)
INCLUDE   := -I$(A)/port -I$(A)/src -I$(R)/gbasd/fatfs -I$(R)/gbasd/include \
             -I$(GBMP3) -I$(A)/vendor/superfw_font -I$(CTRU)/include
CFLAGS    := -O2 -mword-relocations -ffunction-sections -fdata-sections -fwrapv -fno-strict-aliasing -w \
             $(ARCH) $(DEFS) $(INCLUDE)
ASFLAGS   := $(ARCH) $(DEFS) $(INCLUDE) -Wa,-I$(A)/vendor/opendsp -Wa,-I$(A)/vendor/superfw_font -Wa,-I$(A)/data
LDFLAGS   := -specs=3dsx.specs $(ARCH) -Wl,-Map,$(BUILD)/$(NAME).map -Wl,--gc-sections -L$(CTRU)/lib
LIBS      := -lctru -lm

# The GBA build's sources, less its sound output, card drivers, cart clock,
# IWRAM overlays, start code and C library; FatFs itself is replaced by ff_3ds.c.
NOT       := audio diskio runtime iwov rtc
SRC_C     := $(filter-out $(addprefix $(A)/src/,$(addsuffix .c,$(NOT))),$(wildcard $(A)/src/*.c)) \
             $(R)/gbasd/fatfs/ffunicode.c $(GBMP3)/gbmp3.c $(GBMP3)/gbmp3_fast.c \
             $(A)/port/port_time.c $(A)/port/port_3ds.c $(A)/port/ff_3ds.c
SRC_S     := $(A)/src/fonts.S $(A)/src/default_alarm.S $(A)/vendor/opendsp/opendsp.S

# Alarm sounds in the 3DS's other formats (gbamp3's docs/NDS_PORT_PLAN.md):
# FLAC, WAV (dr_libs), OGG Vorbis (stb_vorbis), Opus (libopus + libogg +
# opusfile), AAC / M4A (FAAD2): ../app/port/ext_*.c (gbamp3's).
# NO_FORMATS=1 builds without them.
FMT       := $(A)/vendor/formats
ifneq ($(NO_FORMATS),1)
CFLAGS    += -DGBT_FORMATS
SRC_FMT   := $(A)/port/ext_dec.c $(A)/port/ext_kind.c $(A)/port/ext_impl.c \
             $(wildcard $(FMT)/faad2/*.c) $(FMT)/stb_vorbis/stb_vorbis.c \
             $(addprefix $(FMT)/opus/,$(shell cat $(FMT)/opus/sources.txt)) \
             $(wildcard $(FMT)/ogg/src/*.c) $(wildcard $(FMT)/opusfile/src/*.c)
endif
# (faad2 last: Opus has a structs.h too)
FMT_FLAGS := -I$(FMT)/dr_libs -I$(FMT)/stb_vorbis -I$(FMT)/opusfile/include \
             -I$(FMT)/opus/include -I$(FMT)/opus/celt -I$(FMT)/opus/silk -I$(FMT)/opus/silk/float \
             -I$(FMT)/opus -I$(FMT)/ogg/include \
             -DGBAMP3_FORMATS -DOPUS_BUILD -DVAR_ARRAYS -DHAVE_LRINTF -DHAVE_LRINT -DOP_DISABLE_HTTP -DUSE_DEFAULT_STDLIB \
             -DSTB_VORBIS_NO_PUSHDATA_API -DHAVE_INTTYPES_H=1 -DHAVE_MEMCPY=1 -DHAVE_STRING_H=1 -DHAVE_STDINT_H=1 -DHAVE_SYS_TYPES_H=1 -DSTDC_HEADERS=1 -DAPPLY_DRC -DPACKAGE_VERSION='"2.11"' -I$(FMT)/faad2

obj = $(BUILD)/$(subst /,_,$(subst ../,,$(basename $(1)))).o
OFILES    := $(foreach f,$(SRC_C) $(SRC_S) $(SRC_FMT),$(call obj,$(f)))
SECTIONS  := sh ../nds/sections.sh $(OBJCOPY) $(OBJDUMP)

.PHONY: all clean cia
all: $(NAME).3dsx
BANNERTOOL ?= bannertool
MAKEROM    ?= makerom

$(BUILD):
	@mkdir -p $@

define c_rule
$(call obj,$(1)): $(1) | $(BUILD)
	$(CC) $(CFLAGS) -std=gnu11 -c $(1) -o $$@ && $(SECTIONS) $$@
endef
define s_rule
$(call obj,$(1)): $(1) | $(BUILD)
	$(CC) $(ASFLAGS) -x assembler-with-cpp -c $(1) -o $$@ && $(SECTIONS) $$@
endef
define fmt_rule
$(call obj,$(1)): $(1) | $(BUILD)
	$(CC) $(CFLAGS) $(FMT_FLAGS) -std=gnu11 -c $(1) -o $$@
endef
$(foreach f,$(SRC_C),$(eval $(call c_rule,$(f))))
$(foreach f,$(SRC_FMT),$(eval $(call fmt_rule,$(f))))
$(foreach f,$(SRC_S),$(eval $(call s_rule,$(f))))

$(BUILD)/$(NAME).elf: $(OFILES)
	$(CC) $(LDFLAGS) $(OFILES) -Wl,--start-group $(LIBS) -Wl,--end-group -o $@

$(BUILD)/$(NAME).smdh: icon.png | $(BUILD)
	$(TOOLS)/smdhtool --create "gbatime" "An alarm clock ($(VERSION))" "halimj" icon.png $@

$(NAME).3dsx: $(BUILD)/$(NAME).elf $(BUILD)/$(NAME).smdh
	$(TOOLS)/3dsxtool $< $@ --smdh=$(BUILD)/$(NAME).smdh

# .cia: the same program; banner.png + a short silence for the HOME Menu banner
cia: $(NAME).cia
$(BUILD)/silence.wav: | $(BUILD)
	python3 -c "import wave;w=wave.open('$@','wb');w.setnchannels(2);w.setsampwidth(2);w.setframerate(32728);w.writeframes(bytes(12000));w.close()"
$(BUILD)/banner.bnr: banner.png $(BUILD)/silence.wav
	$(BANNERTOOL) makebanner -i banner.png -a $(BUILD)/silence.wav -o $@
$(BUILD)/cia.smdh: icon.png | $(BUILD)
	$(BANNERTOOL) makesmdh -s "gbatime" -l "gbatime $(VERSION) - an alarm clock" -p "halimj" -i icon.png -o $@
$(NAME).cia: $(BUILD)/$(NAME).elf $(BUILD)/banner.bnr $(BUILD)/cia.smdh $(NAME).rsf
	$(MAKEROM) -f cia -o $@ -elf $< -rsf $(NAME).rsf -icon $(BUILD)/cia.smdh -banner $(BUILD)/banner.bnr -exefslogo -target t

clean:
	rm -rf $(BUILD) $(NAME).3dsx $(NAME).cia
