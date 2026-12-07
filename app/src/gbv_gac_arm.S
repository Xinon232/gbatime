/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * GAC order-8 LPC synthesis for ARM7TDMI, gbamp3's gac4_synth8 (player/src/gac4_arm.S).
 * void gbv_gac_synth8(int32_t *x, const int32_t *c, const int32_t *r)
 * For i = 0..31: x[i] = clamp16(((2048 + sum_k c[k] * x[i-1-k]) mod 2^32 >> 12) + r[i]),
 * with x[-8..-1] the history and r[i] = q[i] * step. Same result as synth()
 * in gbv_gac.c. Coefficients stay in r4-r11; four samples a loop (gbamp3
 * unrolls all 32: IWRAM is short here, and gbavideo's converter codes orders
 * up to 4, for gbv_gac_synth4 below). The count lives on the stack. */
.syntax unified
.arm
.section .iwram.gbvgac_synth8,"ax",%progbits
.global gbv_gac_synth8
.type gbv_gac_synth8,%function
gbv_gac_synth8:
 push {r4-r11,lr}
 ldmia r1,{r4-r11}
 mov r1,#8
 push {r1}
1:
 .rept 4
 ldmdb r0,{r12,lr}           @ x[i-2], x[i-1]
 mul r3,lr,r4
 mla r3,r12,r5,r3
 ldr r12,[r0,#-12]
 ldr lr,[r0,#-16]
 mla r3,r12,r6,r3
 mla r3,lr,r7,r3
 ldr r12,[r0,#-20]
 ldr lr,[r0,#-24]
 mla r3,r12,r8,r3
 mla r3,lr,r9,r3
 ldr r12,[r0,#-28]
 ldr lr,[r0,#-32]
 mla r3,r12,r10,r3
 mla r3,lr,r11,r3
 ldr r12,[r2],#4
 add r3,r3,#2048
 add r3,r12,r3,asr #12
 mov r12,r3,asr #15          @ saturate to signed 16 bits
 teq r12,r3,asr #31
 movne r3,r3,asr #31
 eorne r3,r3,#0x7f00
 eorne r3,r3,#0xff
 str r3,[r0],#4
 .endr
 ldr r1,[sp]
 subs r1,r1,#1
 str r1,[sp]
 bne 1b
 add sp,sp,#4
 pop {r4-r11,lr}
 bx lr
.size gbv_gac_synth8,.-gbv_gac_synth8

/* void gbv_gac_synth4(int32_t *x, const int32_t *c, const int32_t *r): the same
 * for orders up to 4 (c[0..3]; the converter codes gbavideo's sound with
 * orders 1, 2 and 4). x[i-1..i-4] stay in r8-r11, the newest overwriting the
 * oldest, so no sample is loaded again: about half the cycles of synth8. */
.macro S4 n1, n2, n3, n4
 mul r3,\n4,r7
 mla r3,\n1,r4,r3
 mla r3,\n2,r5,r3
 mla r3,\n3,r6,r3
 ldr r12,[r2],#4
 add r3,r3,#2048
 add \n4,r12,r3,asr #12
 mov r12,\n4,asr #15          @ saturate to signed 16 bits
 teq r12,\n4,asr #31
 movne \n4,\n4,asr #31
 eorne \n4,\n4,#0x7f00
 eorne \n4,\n4,#0xff
 str \n4,[r0],#4
.endm
.section .iwram.gbvgac_synth4,"ax",%progbits
.global gbv_gac_synth4
.type gbv_gac_synth4,%function
gbv_gac_synth4:
 push {r4-r11,lr}
 ldmia r1,{r4-r7}
 ldmdb r0,{r8-r11}           @ x[-4], x[-3], x[-2], x[-1]
 mov r1,#4                   @ (8 samples a loop)
1:
 .rept 2
 S4 r11,r10,r9,r8
 S4 r8,r11,r10,r9
 S4 r9,r8,r11,r10
 S4 r10,r9,r8,r11
 .endr
 subs r1,r1,#1
 bne 1b
 pop {r4-r11,lr}
 bx lr
.size gbv_gac_synth4,.-gbv_gac_synth4

/* void gbv_gac_shape9(const int32_t *x, unsigned n4, uint32_t *a, uint32_t *b, int32_t *err):
 * gbv_gac.c's emit9 at 0 dB for n4 groups of four samples: each 16-bit
 * sample plus the error is clamped to [-32768, 32511], rounded to 9 bits
 * (q = (y + 64) >> 7, err = y - q * 128) and split into a = q >> 1 and
 * b = q - a; four a and four b bytes are stored as a word each. */
.macro SH9 sh
 ldr r5,[r0],#4
 add r5,r5,r4                @ y = x + err
 cmp r5,r9
 movgt r5,r9
 cmn r5,#32768
 movlt r5,r12
 add r6,r5,#64
 mov r6,r6,asr #7            @ q
 sub r4,r5,r6,lsl #7         @ err
 mov r5,r6,asr #1            @ a = q >> 1
 sub r6,r6,r5                @ b = q - a
 and r5,r5,#255
 and r6,r6,#255
 orr r7,r7,r5,lsl #\sh
 orr r8,r8,r6,lsl #\sh
.endm
.section .iwram.gbvgac_shape9,"ax",%progbits
.global gbv_gac_shape9
.type gbv_gac_shape9,%function
gbv_gac_shape9:
 push {r4-r9,lr}
 ldr lr,[sp,#28]             @ err pointer (fifth argument)
 ldr r4,[lr]
 ldr r9,=32511
 ldr r12,=-32768
 cmp r1,#0
 beq 2f
1:
 mov r7,#0
 mov r8,#0
 SH9 0
 SH9 8
 SH9 16
 SH9 24
 str r7,[r2],#4
 str r8,[r3],#4
 subs r1,r1,#1
 bne 1b
2:
 str r4,[lr]
 pop {r4-r9,lr}
 bx lr
.ltorg
.size gbv_gac_shape9,.-gbv_gac_shape9

.section .note.GNU-stack,"",%progbits
