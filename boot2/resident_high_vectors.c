/* Replace only the SDK's RAM-vector initialization hook, at its original
 * preinit priority. All SDK reset and CRT code remains in use. */
#include "pico/runtime_init.h"
#include "hardware/irq.h"
#include "hardware/structs/scb.h"
#include <stdint.h>

#if PICO_NO_RAM_VECTOR_TABLE || PICO_NO_FLASH || PICO_RUNTIME_NO_INIT_INSTALL_RAM_VECTOR_TABLE
#error High IRQ vectors require the SDK RAM vector table allocation
#endif
#ifndef PICO_RAM_VECTOR_TABLE_SIZE
#define PICO_RAM_VECTOR_TABLE_SIZE (VTABLE_FIRST_IRQ + PICO_NUM_VTABLE_IRQS)
#endif

extern const uint32_t ch_resident_irq_vectors[], ch_resident_irq_vectors_end[];
extern const uint32_t __vectors[];
extern uint32_t __StackTop;
extern uint32_t ram_vector_table[PICO_RAM_VECTOR_TABLE_SIZE];

void ch_resident_init_high_vectors(void) {
    const uint32_t stored = ((uintptr_t)ch_resident_irq_vectors_end -
                             (uintptr_t)ch_resident_irq_vectors) / sizeof(uint32_t);
    // MSP and Reset are not used for IRQ dispatch. Preserve the resident's
    // own stack top and the active low reset word; never copy low IRQ slots.
    ram_vector_table[0] = (uintptr_t)&__StackTop;
    ram_vector_table[1] = __vectors[1];
    for (uint32_t i = 2; i < PICO_RAM_VECTOR_TABLE_SIZE; ++i)
        ram_vector_table[i] = i < stored ? ch_resident_irq_vectors[i]
                                        : (uintptr_t)__unhandled_user_irq;
    scb_hw->vtor = (uintptr_t)ram_vector_table;
    __asm volatile ("dsb\n\tisb" ::: "memory");
}
PICO_RUNTIME_INIT_FUNC_RUNTIME(ch_resident_init_high_vectors,
                               PICO_RUNTIME_INIT_INSTALL_RAM_VECTOR_TABLE);
