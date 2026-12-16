#ifndef CLASSIC_HANDHELDS_LAUNCHER_CLIENT_H
#define CLASSIC_HANDHELDS_LAUNCHER_CLIENT_H

#include <string.h>
#include "ff.h"
#include "launcher_handoff_hw.h"
#include "launcher_abi.h"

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
