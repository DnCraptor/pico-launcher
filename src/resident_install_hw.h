#ifndef CH_RESIDENT_INSTALL_HW_H
#define CH_RESIDENT_INSTALL_HW_H

#include <pico.h>
#include <hardware/flash.h>
#include <hardware/sync.h>
#include "resident_services.h"
#include "resident_install.h"

/* Use only in a bundled RP2350 ARM application, from core0 before core1,
 * video/audio DMA, USB, SD, PSRAM or other shared XIP users are initialized.
 * The integration must prove boot ownership (including MOS/Kickstarter).
 * This function deliberately does NOT detect ownership or activate boot. */
#ifdef __cplusplus
extern "C" {
#endif
extern const uint8_t __flash_binary_end[];
#ifdef __cplusplus
}
#endif

static inline const uint8_t *ch_install_hw_read(void *context, uint32_t offset, size_t size) {
    (void)context;
    if (offset > CH_INSTALL_XIP_SIZE || size > CH_INSTALL_XIP_SIZE - offset) return NULL;
    return (const uint8_t *)(uintptr_t)(CH_INSTALL_XIP_BASE + offset);
}

static inline bool ch_install_hw_erase(void *context, uint32_t offset) {
    (void)context;
    flash_range_erase(offset, CH_BUNDLE_SECTOR_SIZE);
    return true; /* SDK void API; stage checks readback */
}

static inline bool ch_install_hw_program(void *context, uint32_t offset, const uint8_t *page) {
    (void)context;
    flash_range_program(offset, page, CH_INSTALL_PAGE);
    return true; /* SDK void API; stage checks readback */
}

static inline ch_install_result_t ch_resident_stage_embedded(ch_install_owner_t owner,
        uint32_t app_reset, uint32_t profile, uint32_t video, uint32_t flags) {
    ch_install_request_t request = {
        owner, 0u,
        (uint32_t)(uintptr_t)__ch_resident_bundle_start__,
        (uint32_t)(uintptr_t)__ch_resident_bundle_end__,
        (uint32_t)(uintptr_t)__flash_binary_end,
        app_reset, profile, video, flags, false
    };
    if (owner == CH_INSTALL_UNKNOWN || owner == CH_INSTALL_MOS || owner == CH_INSTALL_KICKSTARTER)
        return ch_install_stage(&request, NULL);
    if (get_core_num() != 0) return CH_INSTALL_DENIED;
    const ch_install_io_t io = {NULL, ch_install_hw_read, ch_install_hw_erase, ch_install_hw_program};
    /* The SDK routines temporarily leave XIP. No second core or DMA may be
     * active, and callbacks are invoked only with XIP restored. */
    uint32_t irq = save_and_disable_interrupts();
    request.flash_bytes = ch_services_flash_capacity_locked();
    // SDK 2.2.0 asserts against its compile-time flash size on writes.
    // Reject rather than panic when the parent was built for a smaller chip.
#ifdef PICO_FLASH_SIZE_BYTES
    if (owner == CH_INSTALL_DIRECT && request.flash_bytes > PICO_FLASH_SIZE_BYTES) {
        restore_interrupts(irq);
        return CH_INSTALL_INVALID;
    }
#endif
    ch_install_result_t result = ch_install_stage(&request, &io);
    restore_interrupts(irq);
    return result;
}
#endif
