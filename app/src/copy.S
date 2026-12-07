/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * copy_frame(dst, src, bytes): word copy, 32 bytes per step (bytes a multiple
 * of 32, both 4-byte aligned). The CPU instead of a DMA so that the sound
 * interrupt keeps running during the 9 ms EWRAM -> VRAM copy. */
.syntax unified
.cpu arm7tdmi
.arm
.section .iwram.copy,"ax",%progbits
.global copy_frame
copy_frame:
 push {r4-r10}
1: ldmia r1!, {r3-r10}
 stmia r0!, {r3-r10}
 subs r2, r2, #32
 bgt 1b
 pop {r4-r10}
 bx lr
.section .note.GNU-stack,"",%progbits
