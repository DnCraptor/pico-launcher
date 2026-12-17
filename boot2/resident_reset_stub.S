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
#if CH_INSTALLABLE_RESIDENT
    /* The packer admits only this explicit, independently bootable variant. */
    .global ch_resident_installable
ch_resident_installable:
#endif
#if CH_EXPERIMENTAL_PRE_CRT
    /* Only core0 and ordinary watchdog timeout. PRE_CRT_MENU optionally
     * handles a validated ENTER_MENU; other commands and legacy images
     * still use SDK startup and before_main(). No calls or stack accesses. */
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
#if CH_EXPERIMENTAL_PRE_CRT_MENU
    movs r6, #0                 /* ordinary handoff by default */
    cmp r1, #0
    beq .Lordinary
    ldr r2, =0x324c4843         /* CH_HANDOFF_MAGIC */
    cmp r1, r2
    bne .Lsdk_reset
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 4)]
    cmp r1, #2                 /* CH_HANDOFF_ENTER_MENU */
    bne .Lsdk_reset
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 8)]
    cmp r1, #0
    bne .Lsdk_reset
    ldr r1, [r0, #(WATCHDOG_SCRATCH0_OFFSET + 12)]
    ldr r2, =(~(0x324c4843 ^ 2) & 0xffffffff)
    cmp r1, r2
    bne .Lsdk_reset
    movs r6, #1
    ldr r0, =0x2007fff8
    b .Larchive
.Lordinary:
#else
    cmp r1, #0
    bne .Lsdk_reset
#endif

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

#if CH_EXPERIMENTAL_PRE_CRT_MENU
.Larchive:
#endif
    /* Only the normal, non-relocated archive. Legacy marker 5 and invalid
     * archives are deliberately left to the established constructor. */
    ldr r1, =0x10fbf000
    ldr.w r2, [r1, #4092]
    ldr r3, =0x3836d91a
    cmp r2, r3
    bne .Lsdk_reset
#if CH_EXPERIMENTAL_PRE_CRT_MENU
    /* Match application_has_menu(): ABI v1, exact size, MENU capability.
     * Use the archived header, not application code or callback pointers. */
    cmp r6, #0
    beq .Larchive_vector
    add.w r7, r1, #0xf00
    ldr r2, [r7]
    ldr r3, =0x414c4843
    cmp r2, r3
    bne .Lsdk_reset
    ldr r2, [r7, #4]
    ldr r3, =0x31494241
    cmp r2, r3
    bne .Lsdk_reset
    ldr r2, [r7, #8]
    cmp r2, #1
    bne .Lsdk_reset
    ldr r2, [r7, #12]
    cmp r2, #32
    bne .Lsdk_reset
    ldr r2, [r7, #16]
    tst r2, #1
    beq .Lsdk_reset
.Larchive_vector:
#endif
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
#if CH_EXPERIMENTAL_PRE_CRT_MENU
    /* Publish an owner token only for an opted-in normal application.
     * The token is tied to the original reset vector, not a flash magic. */
    ldr r7, =0x10fbff00
    ldr r5, [r7]
    ldr r1, =0x414c4843
    cmp r5, r1
    bne .Llegacy_ready
    ldr r5, [r7, #4]
    ldr r1, =0x31494241
    cmp r5, r1
    bne .Llegacy_ready
    ldr r5, [r7, #8]
    cmp r5, #1
    bne .Llegacy_ready
    ldr r5, [r7, #12]
    cmp r5, #32
    bne .Llegacy_ready
    ldr r5, [r7, #16]
    tst r5, #4
    beq .Llegacy_ready
    movs r1, #0
    cmp r6, #0
    beq .Lowner_normal
    str r1, [r0, #4]
    movs r5, #5
    b .Lowner_publish
.Lowner_normal:
    movs r5, #4
.Lowner_publish:
    ldr r7, =(WATCHDOG_BASE + WATCHDOG_SCRATCH0_OFFSET)
    str r1, [r7]
    str r5, [r7, #4]
    str r2, [r7, #8]
    ldr r1, =0x324c4843
    eors r1, r5
    eors r1, r2
    mvns r1, r1
    str r1, [r7, #12]
    ldr r1, =0x324c4843
    str r1, [r7]
    b .Lenter_app
.Llegacy_ready:
    movs r1, #0
    cmp r6, #0
    beq .Lenter_app
    str r1, [r0, #4]            /* clear forced UI on valid ENTER_MENU */
    ldr r7, =(WATCHDOG_BASE + WATCHDOG_SCRATCH0_OFFSET)
    str r1, [r7]                /* invalidate old command first */
    movs r5, #3                 /* CH_HANDOFF_MENU_READY */
    str r5, [r7, #4]
    str r1, [r7, #8]
    ldr r5, =(~(0x324c4843 ^ 3) & 0xffffffff)
    str r5, [r7, #12]
    ldr r5, =0x324c4843
    str r5, [r7]                /* publish signature last */
.Lenter_app:
#endif
    ldr r1, =(PPB_BASE + M33_VTOR_OFFSET)
    str r4, [r1]
    dsb
    isb
    msr msp, r3
    bx r2
#endif
.Lsdk_reset:
    ldr r0, =__vectors
#if CH_INSTALLABLE_RESIDENT
    /* Installed low vectors are the application's, not ours. The SDK reset
     * handler assumes VTOR/MSP were already set by the bootrom, and only
     * later installs the RAM vectors. Select the resident's high SDK table
     * before any CRT work. Activation requires identical initial MSPs. */
    ldr r1, =(PPB_BASE + M33_VTOR_OFFSET)
    str r0, [r1]
    dsb
    isb
#endif
    ldr r0, [r0, #4]
    bx r0
.size ch_resident_reset_stub, . - ch_resident_reset_stub
.ltorg
