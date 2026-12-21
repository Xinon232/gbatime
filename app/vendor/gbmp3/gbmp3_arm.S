@ halimj, 2026. GPL-3.0-or-later. gbmp3 on the ARM7TDMI: the windowing sums of
@ the synthesis filterbank (the C loop in gbmp3_fast.c, gbmp3_synth).
@ void gbmp3_rows(const int32_t *e, const int32_t *o, const int32_t *w,
@                 int16_t *mid, int rows, int wskip, int step)
@ Row 0 gives *mid; row r gives mid[-r * step] and mid[r * step] (the last row
@ only the first). wskip, step in bytes. 14 fraction bits in the sums.
#if !defined(GBMP3_PORT)
    .syntax unified
    .arm
    .section .iwram.gbmp3rows,"ax",%progbits
    .align 2
    .global gbmp3_rows
    .type gbmp3_rows,%function
    .macro taps p
    ldmia \p!,{r3-r6}
    ldmia r2!,{r7-r10}
    mla r11,r3,r7,r11
    mla r11,r4,r8,r11
    mla r11,r5,r9,r11
    mla r11,r6,r10,r11
    ldmia r2!,{r7-r10}
    mla r12,r3,r7,r12
    mla r12,r4,r8,r12
    mla r12,r5,r9,r12
    mla r12,r6,r10,r12
    .endm
    .macro half p, skip          @ row 0: one sum
    ldmia \p!,{r3-r6}
    ldmia r2!,{r7-r10}
    mla r11,r3,r7,r11
    mla r11,r4,r8,r11
    mla r11,r5,r9,r11
    mla r11,r6,r10,r11
    add r2,r2,#\skip
    .endm
    .macro clip16 d, s, mask     @ mask: 0x7fff
    mov \d,\s,asr #14
    mov \s,\d,asr #15
    cmp \s,\d,asr #31
    eorne \d,\mask,\d,asr #31
    .endm
@ stack: 0 hi, 4.. saved registers (9 words), then rows, wskip, step
gbmp3_rows:
    stmfd sp!,{r3-r11,lr}
    mov lr,r3
    mov r11,#0x2000
    sub r0,r0,#64
    add r2,r2,#64
    half r1,16
    half r1,16
    add r1,r1,#32
    ldr r4,[sp,#44]
    add r2,r2,r4
    ldr r5,[sp,#48]
    mov r10,#0x7f00
    orr r10,r10,#0xff
    clip16 r3,r11,r10
    strh r3,[lr],-r5
    add r3,lr,r5,lsl #1
    str r3,[sp]
1:  mov r11,#0x2000
    mov r12,#0x2000
    taps r0
    taps r0
    taps r1
    taps r1
    ldr r4,[sp,#40]              @ rows left
    ldr r5,[sp,#44]
    ldr r6,[sp,#48]
    ldr r7,[sp]                  @ hi
    mov r10,#0x7f00
    orr r10,r10,#0xff
    clip16 r3,r11,r10
    strh r3,[lr],-r6
    sub r0,r0,#96
    add r1,r1,#32
    subs r4,r4,#1
    beq 2f
    clip16 r3,r12,r10
    cmp r4,#0
    strh r3,[r7],r6
    str r4,[sp,#40]
    str r7,[sp]
    add r2,r2,r5
    b 1b
2:  ldmfd sp!,{r3-r11,lr}
    bx lr
    .pool
    .size gbmp3_rows,.-gbmp3_rows

#elif defined(__NDS__)
@ The same on the DS's ARM946E-S: 16-bit window (Q14), SMLAW products, 8
@ fraction bits in the sums.
    .syntax unified
    .arm
    .section .itcm.gbmp3rows,"ax",%progbits
    .align 5
    .global gbmp3_rows
    .type gbmp3_rows,%function
    .macro four d, x, y
    smlawb \d,r3,\x,\d
    smlawt \d,r4,\x,\d
    smlawb \d,r5,\y,\d
    smlawt \d,r6,\y,\d
    .endm
    .macro taps p
    ldmia \p!,{r3-r6}
    ldmia r2!,{r7-r10}
    four r11,r7,r8
    four r12,r9,r10
    .endm
    .macro half p
    ldmia \p!,{r3-r6}
    ldmia r2!,{r7-r10}
    four r11,r7,r8
    .endm
    .macro clip16 d, s
    mov \d,\s,asr #8
    mov \s,\d,asr #15
    cmp \s,\d,asr #31
    eorne \d,r10,\d,asr #31
    .endm
gbmp3_rows:
    stmfd sp!,{r3-r11,lr}
    mov lr,r3
    mov r11,#0x88
    sub r0,r0,#64
    add r2,r2,#32
    half r1
    half r1
    add r1,r1,#32
    ldr r4,[sp,#44]
    add r2,r2,r4
    ldr r5,[sp,#48]
    mov r10,#0x7f00
    orr r10,r10,#0xff
    clip16 r3,r11
    strh r3,[lr],-r5
    add r3,lr,r5,lsl #1
    str r3,[sp]
1:  mov r11,#0x88                @ half a step, and what 16 cut products lose
    mov r12,#0x88
    taps r0
    taps r0
    taps r1
    taps r1
    ldr r4,[sp,#40]              @ rows left
    ldr r5,[sp,#44]
    ldr r6,[sp,#48]
    ldr r7,[sp]                  @ hi
    mov r10,#0x7f00
    orr r10,r10,#0xff
    clip16 r3,r11
    strh r3,[lr],-r6
    sub r0,r0,#96
    add r1,r1,#32
    subs r4,r4,#1
    beq 2f
    clip16 r3,r12
    strh r3,[r7],r6
    str r4,[sp,#40]
    str r7,[sp]
    add r2,r2,r5
    b 1b
2:  ldmfd sp!,{r3-r11,lr}
    bx lr
    .size gbmp3_rows,.-gbmp3_rows
#endif
