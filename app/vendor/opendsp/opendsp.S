/* OpenDSP's firmware for the 3DS's sound processor (github.com/Cellenseres/OpenDSP,
 * BSD-2-Clause, see LICENSE). port_3ds.c loads it when the SD card has no
 * 3ds/dspfirm.cdc. */
    .section .rodata.opendsp_firmware, "a"
    .balign 4
    .global opendsp_firmware
opendsp_firmware:
    .incbin "opendsp.cdc"
opendsp_firmware_end:
    .balign 4
    .global opendsp_firmware_size
opendsp_firmware_size:
    .word opendsp_firmware_end - opendsp_firmware
