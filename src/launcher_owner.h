#ifndef CH_LAUNCHER_OWNER_H
#define CH_LAUNCHER_OWNER_H

#include <stdbool.h>
#include <string.h>
#include "launcher_abi.h"
#include "launcher_handoff.h"
#include "resident_runtime.h"

/* Owner tokens are emitted only by an actual Resident -> app transfer.
 * They are not authentication, and stale high flash signatures on their
 * own do not establish boot ownership. Testable, read-only validation. */
typedef struct ch_launcher_owner {
    uint32_t command, app_reset;
} ch_launcher_owner_t;

static inline uint32_t ch_owner_word(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline bool ch_owner_matches(ch_launcher_owner_t owner, bool rp2040,
        uint32_t image_start, const uint8_t *low, const uint8_t *archive,
        const ch_resident_abi_v2 *abi, const ch_runtime_layout_v1 *runtime) {
    if ((owner.command != CH_HANDOFF_OWNER_READY &&
         owner.command != CH_HANDOFF_OWNER_MENU_READY) ||
        !(owner.app_reset & 1u) || owner.app_reset < 0x10000001u ||
        owner.app_reset >= 0x10fbf000u || image_start != 0x10000000u ||
        !low || !archive || !abi || !runtime ||
        !ch_runtime_layout_valid(runtime) ||
        runtime->heap_limit != (rp2040 ? 0x2003fff8u : 0x20080000u) ||
        ch_owner_word(archive + 4092) != 0x3836d91au)
        return false;
    ch_launcher_abi_v1 app;
    memcpy(&app, archive + CH_LAUNCHER_ABI_OFFSET, sizeof(app));
    if (app.magic0 != CH_LAUNCHER_MAGIC0 || app.magic1 != CH_LAUNCHER_MAGIC1 ||
        app.version != CH_LAUNCHER_ABI_VERSION || app.size != sizeof(app) ||
        !(app.capabilities & CH_LAUNCHER_CAP_OWNER_HANDOFF))
        return false;
    const uint32_t vector = rp2040 ? 256u : 0u;
    const uint32_t msp = ch_owner_word(archive + vector);
    if (msp <= 0x20000000u || msp > (rp2040 ? 0x20042000u : 0x20082000u) ||
        (msp & 7u) || ch_owner_word(archive + vector + 4) != owner.app_reset)
        return false;
    if (rp2040) {
        // BOOT2 has changed; the rest of the low sector must match archives.
        // The actual handoff proves the high reset path executed.
        return ch_resident_abi_matches(abi, 0x10fc0201u) &&
               memcmp(low, archive, 256u) != 0 &&
               memcmp(low + 256, archive + 256, 4092u - 256u) == 0;
    }
    return ch_resident_abi_matches(abi, ch_owner_word(low + 4)) &&
           memcmp(low, archive, 4) == 0 &&
           memcmp(low + 8, archive + 8, 4092u - 8u) == 0;
}
#endif
