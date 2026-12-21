/* halimj, 2026. GPL-3.0-or-later. Freestanding layout of gbatime (gbavideo's). */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY {
 ROM (rx) : ORIGIN = 0x08000000, LENGTH = 32M
 EWRAM (rw) : ORIGIN = 0x02000000, LENGTH = 256K
 IWRAM (rwx) : ORIGIN = 0x03000000, LENGTH = 32K
}
SECTIONS {
 .text : {
  KEEP(*(.text.start))
  *(.text .text.* .romcode)
  *(.rodata .rodata.*)
  . = ALIGN(4);
 } > ROM
 /* IWRAM code and initialised data, copied by start.S. */
 .iwram : {
  __iwram_start = .;
  *(.iwram .iwram.* .iwram_data .iwram_data.*)
  . = ALIGN(4);
  __iwram_end = .;
 } > IWRAM AT> ROM
 __iwram_load = LOADADDR(.iwram);
 /* one IWRAM place for the GB3 decoder or the MP3 decoder (iwov.c copies
  * one of them in; build.py renames their .iwram sections) */
 OVERLAY : NOCROSSREFS {
  .ov_gac { *(.ov_gac .ov_gac.*) . = ALIGN(4); }
  .ov_mp3 { *(.ov_mp3 .ov_mp3.*) . = ALIGN(4); }
 } > IWRAM AT> ROM
 __overlay_start = ADDR(.ov_gac);
 /* the MP3 decoder's work buffers after .ov_mp3 (cleared by gbmp3_init) */
 .ov_mp3_bss __overlay_start + SIZEOF(.ov_mp3) (NOLOAD) : { *(.mp3_scratch) . = ALIGN(4); __ov_mp3_bss_end = .; }
 __overlay_end = MAX(__ov_mp3_bss_end, __overlay_start + SIZEOF(.ov_gac));
 /* (its address given: "> IWRAM" alone would only skip the overlays, not their bss) */
 .iwram_bss __overlay_end (NOLOAD) : {
  __iwram_bss_start = .; *(.iwram_bss .iwram_bss.*) . = ALIGN(4); __iwram_bss_end = .;
 } > IWRAM
 .data : {
  __data_start = .; *(.data .data.* .ewram .ewram.*) . = ALIGN(4); __data_end = .;
 } > EWRAM AT> ROM
 __data_load = LOADADDR(.data);
 .bss (NOLOAD) : {
  __bss_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(4); __bss_end = .;
 } > EWRAM
 __rom_end = LOADADDR(.data) + SIZEOF(.data);
 ASSERT(SIZEOF(.ov_gac) > 0 && SIZEOF(.ov_mp3) > 0, "Empty IWRAM overlay")
 /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .eh_frame* .comment .note*) }
 /* Stacks: system 0x03007e00 down, IRQ 0x03007fa0 down (0x1a0 bytes). */
 ASSERT(__iwram_bss_end <= 0x03007000, "IWRAM: less than 3.5 KiB left for the stack")
 /* 0x0203F000..0x0203FFFF: statistics for the emulator tests (stats.h). */
 ASSERT(__bss_end <= 0x0203F000, "EWRAM overflow into the statistics area")
}
