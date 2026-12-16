#ifndef CH_RESIDENT_API_H
#define CH_RESIDENT_API_H

#include <stdbool.h>
#include <stdint.h>
#include "resident_runtime.h"

/* P2.2b local service table. Calls are valid ONLY with this linked image's
 * initialized CRT, SDK, drivers and allocator. It is not a cross-image ABI.
 * No state pointers, FatFS structs or PSRAM allocations are exposed. */
#define CH_SERVICE_MAGIC 0x56534843u /* CHSV */
#define CH_SERVICE_VERSION 1u

typedef struct ch_service_api_v1 {
    uint32_t magic, version, size, flags;
    void (*input_init)(void);
    void (*keyboard_poll)(void);
    void (*gamepad_poll)(void);
    void (*gamepad_use_core1)(void);
    bool (*sd_mount)(void);
    bool (*sd_unmount)(void);
    uint32_t (*flash_capacity_locked)(void);
    uint32_t (*held_key)(void);
} ch_service_api_v1;

#ifdef __cplusplus
extern "C" {
#endif
extern const ch_service_api_v1 ch_resident_service_api
    __attribute__((section(".ch_service_api")));
#ifdef __cplusplus
}
#endif

#if UINTPTR_MAX == UINT32_MAX
#ifdef __cplusplus
static_assert(sizeof(ch_service_api_v1) == 48u, "CH service table layout");
#else
_Static_assert(sizeof(ch_service_api_v1) == 48u, "CH service table layout");
#endif
#endif
#endif
