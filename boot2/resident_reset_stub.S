/* Standalone experiment: no C calls, stack writes, mode selection, IRQ or
 * VTOR/MSP changes. The original SDK vector table is now in high flash. */
#define CH_EMIT_LOW_BOOT_VECTORS 1
#include "resident_high_vectors.S"

.section .text.ch_resident_reset_stub, "ax", %progbits
.p2align 2
.global ch_resident_reset_stub
.type ch_resident_reset_stub, %function
.thumb_func
ch_resident_reset_stub:
    ldr r0, =__vectors
    ldr r0, [r0, #4]
    bx r0
.size ch_resident_reset_stub, . - ch_resident_reset_stub
.ltorg
