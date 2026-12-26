#ifndef CH_RESIDENT_ACTIVATE_HW_H
#define CH_RESIDENT_ACTIVATE_HW_H

#include "resident_install_hw.h"
#include "resident_activate.h"
#include "launcher_handoff_hw.h"
#include "pico/bootrom.h"
#if !PICO_RP2040
#include "boot/picoboot_constants.h"
#endif

#if PICO_RP2040
#define CH_ACTIVATE_RAM_END 0x20042000u
#define CH_ACTIVATE_MAILBOX 0x2003fff8u
#else
#define CH_ACTIVATE_RAM_END 0x20082000u
#define CH_ACTIVATE_MAILBOX 0x2007fff8u
#endif

/* SDK 2.2.0's erase/program functions execute from RAM. This entire bridge
 * must also be in RAM: sector zero might contain the caller's .text or
 * constants. The ROM recovery pointer is resolved before the erase.
 * On a failed sector-zero readback, do not return to potentially erased
 * application code. No libc call or flash-resident data in that path. */
static bool __no_inline_not_in_flash_func(ch_install_hw_replace)(void *context,
        uint32_t offset, const uint8_t *sector) {
    (void)context;
#if PICO_RP2040
    rom_reset_usb_boot_fn recovery = NULL;
    if (!offset) {
        recovery = (rom_reset_usb_boot_fn)rom_func_lookup_inline(ROM_FUNC_RESET_USB_BOOT);
        if (!recovery) return false;
    }
#else
    rom_reboot_fn recovery = NULL;
    if (!offset) {
        recovery = (rom_reboot_fn)rom_func_lookup_inline(ROM_FUNC_REBOOT);
        if (!recovery) return false;
    }
#endif
    flash_range_erase(offset, CH_BUNDLE_SECTOR_SIZE);
    flash_range_program(offset, sector, CH_BUNDLE_SECTOR_SIZE);
    const volatile uint8_t *actual = (const volatile uint8_t *)(uintptr_t)(CH_INSTALL_XIP_BASE + offset);
    for (uint32_t i = 0; i < CH_BUNDLE_SECTOR_SIZE; ++i) {
        if (actual[i] != sector[i]) {
            if (!offset) {
#if PICO_RP2040
                recovery(0, 0); // BOOTSEL: the ROM USB boot does not return
#else
                recovery(REBOOT2_FLAG_REBOOT_TYPE_BOOTSEL | REBOOT2_FLAG_NO_RETURN_ON_SUCCESS,
                         10, 0, 0);
#endif
                for (;;) {} // ROM failure: never return to broken XIP code
            }
            return false;
        }
    }
    return true;
}

/* Same early-core0 / exclusive flash contract as stage_embedded. Caller
 * provides a full, word-aligned internal SRAM sector (not the default stack
 * and not PSRAM). On successful DIRECT activation this call does NOT return:
 * a normal watchdog timeout runs the installed Resident. Without a flash
 * request its pre-CRT path re-enters the application; with one (flash_hash,
 * the hash of the path in CH_HANDOFF_REQUEST_FILE) the Resident flashes that
 * UF2. The next boot must separately establish RESIDENT ownership before
 * reclaim. No changes or capacity probe whatsoever for external OS ownership. */
static inline ch_install_result_t ch_resident_activate_request(ch_install_owner_t owner,
        uint32_t app_reset, uint32_t profile, uint32_t video, uint32_t flags,
        uint32_t *sector_words, bool overwrite_unknown, const uint32_t *flash_hash) {
    if (owner != CH_INSTALL_DIRECT)
        return ch_resident_stage_embedded(owner, app_reset, profile, video, flags);
    if (get_core_num() != 0) return CH_INSTALL_DENIED;
    const uintptr_t buf = (uintptr_t)sector_words;
    if (buf < 0x20000000u || buf > CH_ACTIVATE_RAM_END - CH_BUNDLE_SECTOR_SIZE || (buf & 3u))
        return CH_INSTALL_INVALID;

    ch_install_request_t request = {
        owner, 0u,
        (uint32_t)(uintptr_t)__ch_resident_bundle_start__,
        (uint32_t)(uintptr_t)__ch_resident_bundle_end__,
        (uint32_t)(uintptr_t)__flash_binary_end,
        app_reset, profile, video, flags, overwrite_unknown
    };
    const ch_install_io_t io = {NULL, ch_install_hw_read, ch_install_hw_erase, ch_install_hw_program};
    const uint32_t irq = save_and_disable_interrupts();
    // Do not consume scratch from another protocol. The ordinary early
    // handoff requires scratch0=0; known CHL2 state is cleared only on success.
    if (watchdog_hw->scratch[0] && watchdog_hw->scratch[0] != CH_HANDOFF_MAGIC) {
        restore_interrupts(irq);
        return CH_INSTALL_DENIED;
    }
    request.flash_bytes = ch_services_flash_capacity_locked();
#ifdef PICO_FLASH_SIZE_BYTES
    if (request.flash_bytes > PICO_FLASH_SIZE_BYTES) {
        restore_interrupts(irq);
        return CH_INSTALL_INVALID;
    }
#endif
    ch_install_result_t result = ch_install_activate(&request, &io, ch_install_hw_replace, sector_words);
    if (result == CH_INSTALL_BOOT_ERROR) {
        // The RAM bridge itself goes directly to ROM on damaged low flash.
        // This catches any other sector-zero verification failure.
        reset_usb_boot(0, 0);
    }
    if (result == CH_INSTALL_ACTIVATED) {
        ch_handoff_clear();
        // The resident's ordinary early handoff (P1: resident_p1_reset.S),
        // or none: a FLASH request goes to the resident's own main().
        *(volatile uint32_t *)(uintptr_t)(CH_ACTIVATE_MAILBOX + 4u) = 0;
        *(volatile uint32_t *)(uintptr_t)CH_ACTIVATE_MAILBOX = flash_hash ? 0u : 0x383da910u;
        if (flash_hash) ch_handoff_set(CH_HANDOFF_FLASH, *flash_hash);
        watchdog_enable(100, true);
        for (;;) {} // no normal app return after changing the boot owner
    }
    restore_interrupts(irq);
    return result;
}

static inline ch_install_result_t ch_resident_activate_embedded(ch_install_owner_t owner,
        uint32_t app_reset, uint32_t profile, uint32_t video, uint32_t flags,
        uint32_t *sector_words) {
    return ch_resident_activate_request(owner, app_reset, profile, video, flags,
                                        sector_words, false, NULL);
}

/* On-demand installation: the Resident stays in the low image and is copied
 * to the high flash only when the user starts another firmware.
 *  1. In the browser: ch_high_identify_flash(), the user's consent if needed,
 *     ch_launcher_write_request(), unmount SD, ch_handoff_set(INSTALL or
 *     INSTALL_OVER, hash) and the application's safe watchdog reset.
 *  2. Early in main(): ch_launcher_take_install(), then
 *     ch_resident_activate_request() with &order.hash. A return is a failure:
 *     nothing was flashed, delete CH_HANDOFF_REQUEST_FILE and tell the user. */
typedef struct ch_install_order {
    bool pending, overwrite_unknown;
    uint32_t hash;
} ch_install_order_t;

static inline ch_install_order_t ch_launcher_take_install(void) {
    ch_install_order_t order = {false, false, 0u};
    const uint32_t command = ch_handoff_pending();
    if (command == CH_HANDOFF_INSTALL || command == CH_HANDOFF_INSTALL_OVER) {
        order.pending = true;
        order.overwrite_unknown = command == CH_HANDOFF_INSTALL_OVER;
        order.hash = watchdog_hw->scratch[2];
        ch_handoff_clear(); // single shot
    }
    return order;
}
#endif
