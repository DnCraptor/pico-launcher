/* Standalone reset experiment. The default trampoline remains unchanged.
 * PRE_CRT optionally handles the ordinary archived-app watchdog path. */
#define CH_EMIT_LOW_BOOT_VECTORS 1
#include "resident_high_vectors.S"
#if CH_EXPERIMENTAL_PRE_CRT
#include "hardware/regs/watchdog.h"
#include "hardware/regs/m33.h"
#endif

.section .text.ch_resident_reset_stub, "ax", %progbits
.p2align 2
.global ch_resident_reset_stub
.type ch_resident_reset_stub, %function
.thumb_func
ch_resident_reset_stub:
#if CH_EXPERIMENTAL_PRE_CRT
    /* Only core0, ordinary watchdog timeout, no scratch handoff protocol.
     * All explicit commands, legacy images and other boots use the existing
     * SDK startup and before_main(). No calls or stack accesses here. */
    ldr r0, =SIO_BASE
    ldr r0, [r0, #SIO_CPUID_OFFSET]
    cmp r0, #0
    bne .Lsdk_reset
    ldr r0, =WATCHDOG_BASE
    ldr r1, [r0, #WATCHDOG_REASON_OFFSET]
    cmp r1, #WATCHDOG_REASON_TIMER_BITS
    bne .Lsdk_reset
    ldr r1, [r0, #WATCHDOG_SCRATCH4_OFFSET]
    ldr r2, =0x6ab73121 /* SDK 2.2.0 WATCHDOG_NON_REBOOT_MAGIC */
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, [r0, #WATCHDOG_SCRATCH0_OFFSET]
    cmp r1, #0
    bne .Lsdk_reset

    /* Check the same legacy SRAM words used by main/before_main(). */
    ldr r0, =0x2007fff8
    ldr r1, [r0]
    ldr r2, =0x383da910
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, [r0, #4]
    ldr r2, =0x17f00fff
    cmp r1, r2
    beq .Lsdk_reset

    /* Only the normal, non-relocated archive. Legacy marker 5 and invalid
     * archives are deliberately left to the established constructor. */
    ldr r1, =0x10fbf000
    ldr.w r2, [r1, #4092]
    ldr r3, =0x3836d91a
    cmp r2, r3
    bne .Lsdk_reset
    ldr r3, [r1]      /* original application MSP */
    ldr r2, [r1, #4]  /* original application Reset */
    tst r2, #1
    beq .Lsdk_reset
    ldr r4, =0x10000000
    cmp r2, r4
    blo .Lsdk_reset
    cmp r2, r1
    bhs .Lsdk_reset
    ldr r5, =0x20000000
    cmp r3, r5
    bls .Lsdk_reset
    ldr r5, =0x20082000
    cmp r3, r5
    bhi .Lsdk_reset
    tst r3, #7
    bne .Lsdk_reset

    /* The low sector is still the active application's vector table, with
     * only Reset overridden. Confirm both that hook and its original MSP.
     * This also excludes a debug entry without the matching low header. */
    ldr r5, [r4, #4]
    ldr r1, =ch_resident_reset_stub
    cmp r5, r1
    bne .Lsdk_reset
    ldr r5, [r4]
    cmp r5, r3
    bne .Lsdk_reset

    /* Commit the one-shot request only after every check passed. MSP is
     * the same value as the low boot vector, so retain bootrom's MSPLIM.
     * The application starts with its own vectors, then its own SDK CRT. */
    movs r1, #0
    str r1, [r0]
    ldr r1, =(PPB_BASE + M33_VTOR_OFFSET)
    str r4, [r1]
    dsb
    isb
    msr msp, r3
    bx r2
#endif
.Lsdk_reset:
    ldr r0, =__vectors
    ldr r0, [r0, #4]
    bx r0
.size ch_resident_reset_stub, . - ch_resident_reset_stub
.ltorg
