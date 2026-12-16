/* Experimental interrupt vector source for Pico SDK 2.2.0, RP2350 ARM.
 * In HIGHVEC the first two words are filled by the runtime hook.
 * RESET_STUB includes this source separately to emit the low boot table. */
#include "pico.h"
#include "pico/asm_helper.S"
#include "pico/platform/cpu_regs.h"
#include "hardware/regs/addressmap.h"
#include "hardware/regs/sio.h"
#include "pico/binary_info/defs.h"
#include "boot/picobin.h"
#include "pico/bootrom.h"

pico_default_asm_setup
#ifdef CH_EMIT_LOW_BOOT_VECTORS
.section .ch_boot_vectors, "a", %progbits
.p2align 9
.global ch_resident_low_vectors
ch_resident_low_vectors:
    .word __StackTop, ch_resident_reset_stub
#else
.section .flashdata.ch_resident_irq_vectors, "a", %progbits
.p2align 9
.global ch_resident_irq_vectors
.global ch_resident_irq_vectors_end
ch_resident_irq_vectors:
    .word 0, 0 /* MSP/Reset are not IRQ handlers */
#endif
#if PICO_MINIMAL_STORED_VECTOR_TABLE
    .word isr_invalid, isr_invalid
#else
    .word isr_nmi, isr_hardfault
    .word isr_memmanage, isr_busfault, isr_usagefault, isr_securefault
    .word isr_invalid, isr_invalid, isr_invalid
    .word isr_svcall, isr_debugmonitor, isr_invalid, isr_pendsv, isr_systick
#if PICO_NUM_VTABLE_IRQS > 80
#error Extend the IRQ vector list to match Pico SDK
#endif
.macro ch_irq_word num func
.if \num < PICO_NUM_VTABLE_IRQS
    .word \func
.endif
.endm
ch_irq_word 0 isr_irq0
ch_irq_word 1 isr_irq1
ch_irq_word 2 isr_irq2
ch_irq_word 3 isr_irq3
ch_irq_word 4 isr_irq4
ch_irq_word 5 isr_irq5
ch_irq_word 6 isr_irq6
ch_irq_word 7 isr_irq7
ch_irq_word 8 isr_irq8
ch_irq_word 9 isr_irq9
ch_irq_word 10 isr_irq10
ch_irq_word 11 isr_irq11
ch_irq_word 12 isr_irq12
ch_irq_word 13 isr_irq13
ch_irq_word 14 isr_irq14
ch_irq_word 15 isr_irq15
ch_irq_word 16 isr_irq16
ch_irq_word 17 isr_irq17
ch_irq_word 18 isr_irq18
ch_irq_word 19 isr_irq19
ch_irq_word 20 isr_irq20
ch_irq_word 21 isr_irq21
ch_irq_word 22 isr_irq22
ch_irq_word 23 isr_irq23
ch_irq_word 24 isr_irq24
ch_irq_word 25 isr_irq25
ch_irq_word 26 isr_irq26
ch_irq_word 27 isr_irq27
ch_irq_word 28 isr_irq28
ch_irq_word 29 isr_irq29
ch_irq_word 30 isr_irq30
ch_irq_word 31 isr_irq31
ch_irq_word 32 isr_irq32
ch_irq_word 33 isr_irq33
ch_irq_word 34 isr_irq34
ch_irq_word 35 isr_irq35
ch_irq_word 36 isr_irq36
ch_irq_word 37 isr_irq37
ch_irq_word 38 isr_irq38
ch_irq_word 39 isr_irq39
ch_irq_word 40 isr_irq40
ch_irq_word 41 isr_irq41
ch_irq_word 42 isr_irq42
ch_irq_word 43 isr_irq43
ch_irq_word 44 isr_irq44
ch_irq_word 45 isr_irq45
ch_irq_word 46 isr_irq46
ch_irq_word 47 isr_irq47
ch_irq_word 48 isr_irq48
ch_irq_word 49 isr_irq49
ch_irq_word 50 isr_irq50
ch_irq_word 51 isr_irq51
ch_irq_word 52 isr_irq52
ch_irq_word 53 isr_irq53
ch_irq_word 54 isr_irq54
ch_irq_word 55 isr_irq55
ch_irq_word 56 isr_irq56
ch_irq_word 57 isr_irq57
ch_irq_word 58 isr_irq58
ch_irq_word 59 isr_irq59
ch_irq_word 60 isr_irq60
ch_irq_word 61 isr_irq61
ch_irq_word 62 isr_irq62
ch_irq_word 63 isr_irq63
ch_irq_word 64 isr_irq64
ch_irq_word 65 isr_irq65
ch_irq_word 66 isr_irq66
ch_irq_word 67 isr_irq67
ch_irq_word 68 isr_irq68
ch_irq_word 69 isr_irq69
ch_irq_word 70 isr_irq70
ch_irq_word 71 isr_irq71
ch_irq_word 72 isr_irq72
ch_irq_word 73 isr_irq73
ch_irq_word 74 isr_irq74
ch_irq_word 75 isr_irq75
ch_irq_word 76 isr_irq76
ch_irq_word 77 isr_irq77
ch_irq_word 78 isr_irq78
ch_irq_word 79 isr_irq79
#endif
#ifndef CH_EMIT_LOW_BOOT_VECTORS
ch_resident_irq_vectors_end:
#endif
