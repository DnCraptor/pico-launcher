#ifndef CH_RESIDENT_RUNTIME_H
#define CH_RESIDENT_RUNTIME_H

#include <stdint.h>
#include "launcher_abi.h"

/* This manifest describes the independently linked resident image.
 * It is metadata, NOT permission to call the resident code from another CRT.
 * Keep the first 24-byte P2 boot descriptor unchanged. */
#define CH_RUNTIME_ADDRESS (CH_RESIDENT_ABI_ADDRESS + 24u)
#define CH_RUNTIME_MAGIC 0x54524843u /* CHRT */
#define CH_RUNTIME_VERSION 1u
#define CH_RUNTIME_LOCAL_CRT_ONLY 1u

typedef struct ch_runtime_layout_v1 {
    uint32_t magic, version, size, flags;
    uint32_t flash_start, flash_end;
    uint32_t api_address, api_size;
    uint32_t ram_start, ram_static_end, heap_start, heap_limit;
    uint32_t data_start, data_end, data_load;
    uint32_t bss_start, bss_end;
    uint32_t scratch_x_start, scratch_x_end, scratch_x_load;
    uint32_t stack1_bottom, stack1_top;
    uint32_t scratch_y_start, scratch_y_end, scratch_y_load;
    uint32_t stack0_bottom, stack0_top;
} ch_runtime_layout_v1;

/* Check a flash interval without overflow. Empty sections have no LMA
 * requirement: some linkers give zero-length sections a RAM LMA. */
static inline int ch_runtime_copy_range_valid(uint32_t first, uint32_t last,
        uint32_t load, uint32_t flash_first, uint32_t flash_last) {
    return last >= first && (last == first ||
        (load >= flash_first && load <= flash_last && last - first <= flash_last - load));
}

static inline int ch_runtime_layout_valid(const ch_runtime_layout_v1 *p) {
    return p && p->magic == CH_RUNTIME_MAGIC && p->version == CH_RUNTIME_VERSION &&
        p->size == sizeof(*p) && p->flags == CH_RUNTIME_LOCAL_CRT_ONLY &&
        p->flash_start == CH_RESIDENT_ABI_ADDRESS &&
        p->flash_end <= 0x11000000u &&
        p->flash_end >= CH_RUNTIME_ADDRESS + sizeof(*p) &&
        p->api_address == CH_RUNTIME_ADDRESS + sizeof(*p) &&
        p->api_address <= p->flash_end && p->api_size == 48u &&
        p->api_size <= p->flash_end - p->api_address &&
        p->ram_start == 0x20000000u &&
        ((p->heap_limit == 0x20080000u && p->scratch_x_start == 0x20080000u) ||
         (p->heap_limit == 0x2003fff8u && p->scratch_x_start == 0x20040000u)) &&
        p->ram_start <= p->data_start && p->data_start <= p->data_end &&
        p->data_end <= p->bss_start && p->bss_start <= p->bss_end &&
        p->bss_end <= p->heap_start && p->heap_start <= p->ram_static_end &&
        p->ram_static_end <= p->heap_limit &&
        p->scratch_x_start <= p->scratch_x_end &&
        p->scratch_x_end <= p->stack1_bottom && p->stack1_bottom <= p->stack1_top &&
        p->stack1_top == p->scratch_x_start + 4096u &&
        p->scratch_y_start == p->stack1_top &&
        p->scratch_y_start <= p->scratch_y_end &&
        p->scratch_y_end <= p->stack0_bottom && p->stack0_bottom <= p->stack0_top &&
        p->stack0_top == p->scratch_y_start + 4096u &&
        ch_runtime_copy_range_valid(p->data_start, p->data_end, p->data_load,
            p->flash_start, p->flash_end) &&
        ch_runtime_copy_range_valid(p->scratch_x_start, p->scratch_x_end,
            p->scratch_x_load, p->flash_start, p->flash_end) &&
        ch_runtime_copy_range_valid(p->scratch_y_start, p->scratch_y_end,
            p->scratch_y_load, p->flash_start, p->flash_end);
}

#if defined(__cplusplus)
static_assert(sizeof(ch_runtime_layout_v1) == 108u, "CH runtime wire layout");
#else
_Static_assert(sizeof(ch_runtime_layout_v1) == 108u, "CH runtime wire layout");
#endif
#endif
