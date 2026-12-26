#ifndef CLASSIC_HANDHELDS_LAUNCHER_CLIENT_H
#define CLASSIC_HANDHELDS_LAUNCHER_CLIENT_H

#include <string.h>
#include "ff.h"
#include "launcher_handoff_hw.h"
#include "launcher_abi.h"
#include "launcher_owner.h"

/* Call once in the app CRT, before other code can clear scratch 0..3.
 * A direct/legacy/external boot has no affirmative token: no high reads.
 * A failed match never grants permission to issue a flash request. */
static inline bool ch_launcher_owner_valid(ch_launcher_owner_t owner, uint32_t image_start) {
    if ((owner.command != CH_HANDOFF_OWNER_READY && owner.command != CH_HANDOFF_OWNER_MENU_READY) ||
        image_start != 0x10000000u) return false;
    return ch_owner_matches(owner,
#if PICO_RP2040
        true,
#else
        false,
#endif
        image_start,
        (const uint8_t *)0x10000000u, (const uint8_t *)0x10fbf000u,
        (const ch_resident_abi_v2 *)CH_RESIDENT_ABI_ADDRESS,
        (const ch_runtime_layout_v1 *)CH_RUNTIME_ADDRESS);
}

static inline ch_launcher_owner_t ch_launcher_take_owner(uint32_t image_start) {
    ch_launcher_owner_t owner = {ch_handoff_pending(), watchdog_hw->scratch[2]};
    if (owner.command == CH_HANDOFF_OWNER_READY || owner.command == CH_HANDOFF_OWNER_MENU_READY) {
        ch_handoff_clear();
        if (ch_launcher_owner_valid(owner, image_start)) return owner;
    } else if (owner.command == CH_HANDOFF_MENU_READY) {
        ch_handoff_clear(); // legacy menu transfer, not proof of ownership
    }
    ch_launcher_owner_t unknown = {0, 0};
    return unknown;
}

/* Close all app files before calling: only the request file, no scratch. */
static inline bool ch_launcher_write_request(const char *path, uint32_t *hash) {
    if (!path || !hash) return false;
    size_t len = 0;
    while (len <= CH_HANDOFF_PATH_MAX && path[len]) ++len;
    if (!ch_handoff_valid_path(path, len)) return false;
    FIL file;
    if (f_open(&file, CH_HANDOFF_REQUEST_FILE, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return false;
    UINT written = 0;
    const FRESULT result = f_write(&file, path, (UINT)len, &written);
    const FRESULT closed = f_close(&file);
    if (result != FR_OK || written != len || closed != FR_OK) {
        f_unlink(CH_HANDOFF_REQUEST_FILE);
        return false;
    }
    *hash = ch_handoff_path_hash(path, len);
    return true;
}

/* Close all app files before calling. Only persist the request; the app
 * unmounts SD, arms CH_HANDOFF_FLASH and performs its safe hardware reset.
 * No resetting, high flash programming or scratch modifications here. */
static inline bool ch_launcher_prepare_flash(ch_launcher_owner_t owner,
        uint32_t image_start, const char *path, uint32_t *hash) {
    if (!path || !hash || watchdog_hw->scratch[0] ||
        !ch_launcher_owner_valid(owner, image_start)) return false;
    return ch_launcher_write_request(path, hash);
}

/* Check only after standalone execution has been established. */
static inline int ch_launcher_resident_compatible(void) {
    const ch_resident_abi_v2 *abi = (const ch_resident_abi_v2 *)CH_RESIDENT_ABI_ADDRESS;
    return ch_resident_abi_matches(abi, *(const uint32_t *)0x10000004u);
}

/* The app must already have positively identified a P2-compatible resident
 * launcher as its active boot owner. Never call under MOS/Kickstarter or with
 * a legacy resident loader. SD must be mounted; caller must stop other file
 * users and flush/close its own files before calling. On success this resets
 * the MCU; on failure it returns 0 without arming a request. */
static inline int ch_launcher_flash_uf2(const char *path) {
    if (!path || !ch_launcher_resident_compatible())
        return 0;
    size_t len = 0;
    while (len <= CH_HANDOFF_PATH_MAX && path[len])
        ++len;
    if (!ch_handoff_valid_path(path, len))
        return 0;
    ch_handoff_clear();
    FIL file;
    if (f_open(&file, CH_HANDOFF_REQUEST_FILE, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return 0;
    UINT written = 0;
    const FRESULT result = f_write(&file, path, (UINT)len, &written);
    const FRESULT closed = f_close(&file);
    if (result != FR_OK || written != len || closed != FR_OK) {
        f_unlink(CH_HANDOFF_REQUEST_FILE);
        return 0;
    }
    ch_handoff_set(CH_HANDOFF_FLASH, ch_handoff_path_hash(path, len));
    watchdog_enable(100, true);
    while (1) { }
}
#endif
