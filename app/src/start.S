/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * Freestanding GBA start-up: stacks, IWRAM / EWRAM data copy, BSS clear,
 * then main(). No SDK start files or runtime libraries. */
.syntax unified
.cpu arm7tdmi
.arm
.section .text.start,"ax"
.global _start
_start:
 b reset
 .space 188                  @ header, filled in by gbafix
reset:
 ldr r0, =0x04000208
 mov r1, #0
 strh r1, [r0]               @ IME off until main sets the handler
 mov r0, #0x12               @ IRQ mode
 msr cpsr_c, r0
 ldr sp, =0x03007fa0
 mov r0, #0x1f               @ system mode, IRQs on
 msr cpsr_c, r0
 ldr sp, =0x03007e00
 ldr r0, =__iwram_load
 ldr r1, =__iwram_start
 ldr r2, =__iwram_end
1: cmp r1, r2
 ldrlo r3, [r0], #4
 strlo r3, [r1], #4
 blo 1b
 ldr r0, =__data_load
 ldr r1, =__data_start
 ldr r2, =__data_end
2: cmp r1, r2
 ldrlo r3, [r0], #4
 strlo r3, [r1], #4
 blo 2b
 mov r3, #0
 ldr r1, =__iwram_bss_start
 ldr r2, =__iwram_bss_end
3: cmp r1, r2
 strlo r3, [r1], #4
 blo 3b
 ldr r1, =__bss_start
 ldr r2, =__bss_end
4: cmp r1, r2
 strlo r3, [r1], #4
 blo 4b
 ldr r0, =main
 mov lr, pc
 bx r0
5: b 5b
.pool
.section .note.GNU-stack,"",%progbits
