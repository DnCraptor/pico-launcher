/* RP2040-only early handoff. BOOT2 has configured XIP, VTOR and MSP.
 * Use no stack, SRAM runtime state, SDK calls or peripheral initialization.
 * Other boot paths, including explicit handoff commands and legacy images,
 * retain the existing SDK Reset and before_main() behavior. */
#include "hardware/regs/addressmap.h"
#include "hardware/regs/watchdog.h"
#include "hardware/regs/m0plus.h"

.syntax unified
.cpu cortex-m0plus
.thumb
.section .ch_p1_reset, "ax", %progbits
.p2align 2
.global ch_p1_reset
.type ch_p1_reset, %function
.thumb_func
ch_p1_reset:
    mrs r7, primask
    cpsid i
    ldr r0, =WATCHDOG_BASE
    ldr r1, [r0, #WATCHDOG_REASON_OFFSET]
    cmp r1, #WATCHDOG_REASON_TIMER_BITS
    bne .Lsdk_reset
    ldr r1, [r0, #WATCHDOG_SCRATCH4_OFFSET]
    ldr r2, =0x6ab73121 /* SDK watchdog_enable magic */
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, [r0, #WATCHDOG_SCRATCH0_OFFSET]
    ldr r2, =0x324c4843 /* Explicit CHL2 commands belong to before_main. */
    cmp r1, r2
    beq .Lsdk_reset

    ldr r0, =0x2003fff8
    ldr r1, [r0]
    ldr r2, =0x383da910
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, [r0, #4]
    ldr r2, =0x17f00fff
    cmp r1, r2
    beq .Lsdk_reset

    ldr r1, =0x10fbfffc
    ldr r1, [r1]
    ldr r2, =0x3836d91a
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, =0x10fbf100
    ldr r2, [r1]      /* original MSP */
    ldr r3, [r1, #4] /* original Reset */
    movs r5, #7
    tst r2, r5
    bne .Lsdk_reset
    ldr r5, =0x20000000
    cmp r2, r5
    bls .Lsdk_reset
    ldr r5, =0x20042000
    cmp r2, r5
    bhi .Lsdk_reset
    movs r5, #1
    tst r3, r5
    beq .Lsdk_reset
    ldr r4, =0x10000100
    cmp r3, r4
    blo .Lsdk_reset
    ldr r5, =0x10fbf000
    cmp r3, r5
    bhs .Lsdk_reset
    /* P1 preserves BOOT2, not Reset. Both low vectors must match archive. */
    ldr r5, [r4]
    cmp r5, r2
    bne .Lsdk_reset
    ldr r5, [r4, #4]
    cmp r5, r3
    bne .Lsdk_reset

    movs r1, #0
    str r1, [r0] /* consume only a validated ordinary handoff */
    ldr r1, =(PPB_BASE + M0PLUS_VTOR_OFFSET)
    str r4, [r1]
    dsb
    isb
    msr msp, r2
    msr primask, r7
    bx r3

.Lsdk_reset:
    /* BOOT2 already selected the genuine high SDK table and its MSP. */
    ldr r0, =__vectors
    ldr r0, [r0, #4]
    msr primask, r7
    bx r0
.size ch_p1_reset, . - ch_p1_reset
.ltorg
