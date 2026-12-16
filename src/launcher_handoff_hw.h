#ifndef CLASSIC_HANDHELDS_LAUNCHER_HANDOFF_HW_H
#define CLASSIC_HANDHELDS_LAUNCHER_HANDOFF_HW_H

#include "launcher_handoff.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"

/* Only use after a normal watchdog timeout, not a cold boot or ROM reboot. */
static inline uint32_t ch_handoff_pending(void) {
    if (!watchdog_caused_reboot())
        return 0;
    return ch_handoff_decode(watchdog_hw->scratch[0], watchdog_hw->scratch[1],
                             watchdog_hw->scratch[2], watchdog_hw->scratch[3]);
}

static inline void ch_handoff_clear(void) {
    /* Do not touch scratch belonging to an unrelated protocol. */
    if (watchdog_hw->scratch[0] == CH_HANDOFF_MAGIC) {
        watchdog_hw->scratch[0] = 0;
        watchdog_hw->scratch[1] = 0;
        watchdog_hw->scratch[2] = 0;
        watchdog_hw->scratch[3] = 0;
    }
}

static inline void ch_handoff_set(uint32_t command, uint32_t argument) {
    watchdog_hw->scratch[0] = 0;
    watchdog_hw->scratch[1] = command;
    watchdog_hw->scratch[2] = argument;
    watchdog_hw->scratch[3] = ch_handoff_check(command, argument);
    watchdog_hw->scratch[0] = CH_HANDOFF_MAGIC;
}

/* In an ABI-aware app: consume after C runtime startup, before opening UI. */
static inline int ch_launcher_take_menu_request(void) {
    if (ch_handoff_pending() != CH_HANDOFF_MENU_READY)
        return 0;
    ch_handoff_clear();
    return 1;
}
#endif
