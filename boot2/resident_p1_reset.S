/* RP2040-only early handoff. BOOT2 has configured XIP, VTOR and MSP.
 * Use no stack, SRAM runtime state, SDK calls or peripheral initialization.
 * Other boot paths, including FLASH requests and legacy images,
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
#if CH_INSTALLABLE_RESIDENT
    /* The packer admits only this explicit, independently bootable variant. */
    .global ch_resident_installable
ch_resident_installable:
#endif
    mrs r7, primask
    cpsid i
    ldr r0, =WATCHDOG_BASE
    ldr r1, [r0, #WATCHDOG_REASON_OFFSET]
    cmp r1, #WATCHDOG_REASON_TIMER_BITS
    bne .Learly_fail
    ldr r1, [r0, #WATCHDOG_SCRATCH4_OFFSET]
    ldr r2, =0x6ab73121 /* SDK watchdog_enable magic */
    cmp r1, r2
    bne .Learly_fail
    ldr r1, [r0, #WATCHDOG_SCRATCH0_OFFSET]
    movs r6, #0
    ldr r2, =0x324c4843
    cmp r1, r2
    bne .Lordinary
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 4)]
    cmp r1, #2
    bne .Learly_fail
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 8)]
    cmp r1, #0
    bne .Learly_fail
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 12)]
    ldr r2, =(~(0x324c4843 ^ 2) & 0xffffffff)
    cmp r1, r2
    bne .Learly_fail
    movs r6, #1
    ldr r0, =0x2003fff8
    b .Larchive
.Lordinary:
    cmp r1, #0
    bne .Learly_fail
    ldr r0, =0x2003fff8
    ldr r1, [r0]
    ldr r2, =0x383da910
    cmp r1, r2
    bne .Learly_fail
    ldr r1, [r0, #4]
    ldr r2, =0x17f00fff
    cmp r1, r2
    beq .Learly_fail
    b .Larchive
.Learly_fail:
    b .Lsdk_reset
.Larchive:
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

    /* Verify the app descriptor before consuming explicit MENU requests.
     * Preserve the menu flag in r12 while checking the four header words. */
    mov r12, r6
    ldr r6, =0x10fbff00
    ldr r5, [r6]
    ldr r1, =0x414c4843
    cmp r5, r1
    bne .Lno_abi
    ldr r5, [r6, #4]
    ldr r1, =0x31494241
    cmp r5, r1
    bne .Lno_abi
    ldr r5, [r6, #8]
    cmp r5, #1
    bne .Lno_abi
    ldr r5, [r6, #12]
    cmp r5, #32
    bne .Lno_abi
    ldr r5, [r6, #16]
    mov r6, r12
    cmp r6, #0
    beq .Lcheck_owner
    movs r1, #1
    tst r5, r1
    beq .Lsdk_reset
.Lcheck_owner:
    movs r1, #4
    tst r5, r1
    beq .Llegacy
    movs r1, #4
    cmp r6, #0
    beq .Lpublish
    movs r1, #5
    b .Lpublish
.Lno_abi:
    mov r6, r12
    cmp r6, #0
    bne .Lsdk_reset
.Llegacy:
    cmp r6, #0
    beq .Lordinary_done
    movs r1, #3
.Lpublish:
    movs r5, #0
    str r5, [r0]
    cmp r6, #0
    beq .Lscratch
    str r5, [r0, #4]
.Lscratch:
    ldr r6, =(WATCHDOG_BASE + WATCHDOG_SCRATCH0_OFFSET)
    str r5, [r6]
    str r1, [r6, #4]
    cmp r1, #3
    bne .Lowner_argument
    movs r0, #0
    b .Largument
.Lowner_argument:
    mov r0, r3
.Largument:
    str r0, [r6, #8]
    ldr r5, =0x324c4843
    eors r1, r5
    eors r1, r0
    mvns r1, r1
    str r1, [r6, #12]
    str r5, [r6]
    b .Lenter_app
.Lordinary_done:
    movs r1, #0
    str r1, [r0]
.Lenter_app:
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
