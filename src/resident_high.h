#ifndef CH_RESIDENT_HIGH_H
#define CH_RESIDENT_HIGH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "launcher_abi.h"

/* What lies in the top 260 KiB of the flash (ZERO_BLOCK and the high 256 KiB)
 * before a Resident is copied there. Read-only. This is NOT a boot owner:
 * a signature may be left from a firmware that no longer boots. It answers
 * only "whose data would the copy destroy". */
typedef enum ch_high_kind {
    CH_HIGH_EMPTY = 0,  /* erased */
    CH_HIGH_LAUNCHER,   /* our own Resident: may be updated in place */
    CH_HIGH_MOS,        /* Murmulator OS / MOS2: never overwrite */
    CH_HIGH_UNKNOWN     /* anything else: only with the user's consent */
} ch_high_kind_t;

#define CH_HIGH_SECTOR 4096u
#define CH_HIGH_ZERO_OFFSET 0x00FBF000u
#define CH_HIGH_OFFSET 0x00FC0000u
#define CH_HIGH_MOS_TABLE_OFFSET 0x00FFF000u
#define CH_HIGH_XIP_END 0x01000000u
/* The API table of both Murmulator OS generations is linked to 0x10FFF000
 * and begins with functions of FreeRTOS and stdio: Thumb pointers. */
#define CH_HIGH_MOS_ENTRIES 32u
/* Murmulator OS 0.3.7+ is a boot owner too: it keeps the descriptor of a
 * Resident here for the firmwares, and its own signature behind it. */
#define CH_HIGH_MOS_OWNER_OFFSET 0xC0u
#define CH_HIGH_MOS_OWNER_MAGIC 0x4C534F4Du /* MOSL */

typedef const uint8_t *(*ch_high_read_t)(void *context, uint32_t offset, size_t size);

static inline uint32_t ch_high_word(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline bool ch_high_blank(const uint8_t *p) {
    for (uint32_t i = 0; i < CH_HIGH_SECTOR; i += 4u)
        if (ch_high_word(p + i) != 0xffffffffu) return false;
    return true;
}

static inline bool ch_high_is_launcher(const uint8_t *p) {
    const uint32_t start = ch_high_word(p + 16), end = ch_high_word(p + 20);
    return ch_high_word(p) == CH_RESIDENT_MAGIC0 && ch_high_word(p + 4) == CH_RESIDENT_MAGIC1 &&
           ch_high_word(p + 12) >= 24u && start > CH_RESIDENT_ABI_ADDRESS &&
           start < end && end <= 0x11000000u;
}

static inline bool ch_high_is_mos(const uint8_t *table) {
    uint32_t previous = 0;
    for (uint32_t i = 0; i < CH_HIGH_MOS_ENTRIES; ++i) {
        const uint32_t w = ch_high_word(table + i * 4u);
        if (!(w & 1u) || w == previous ||
            !((w >= 0x10000000u && w < 0x11000000u) || (w >= 0x20000000u && w < 0x20082000u)))
            return false;
        previous = w;
    }
    return true;
}

/* Logical XIP offsets: a chip smaller than 16 MiB repeats in the window, so
 * they reach its physical top. read() returns one sector at a time; NULL
 * counts as unknown data. */
static inline ch_high_kind_t ch_high_identify(ch_high_read_t read, void *context) {
    const uint8_t *p = read ? read(context, CH_HIGH_OFFSET, CH_HIGH_SECTOR) : NULL;
    if (!p) return CH_HIGH_UNKNOWN;
    /* First: a Resident copied over an OS leaves the OS table behind. Its
     * update touches only its own sectors. A descriptor written by the OS
     * itself is not a Resident. */
    if (ch_high_is_launcher(p) &&
        ch_high_word(p + CH_HIGH_MOS_OWNER_OFFSET) != CH_HIGH_MOS_OWNER_MAGIC)
        return CH_HIGH_LAUNCHER;
    p = read(context, CH_HIGH_MOS_TABLE_OFFSET, CH_HIGH_SECTOR);
    if (!p) return CH_HIGH_UNKNOWN;
    if (ch_high_is_mos(p)) return CH_HIGH_MOS;
    for (uint32_t at = CH_HIGH_OFFSET; at < CH_HIGH_XIP_END; at += CH_HIGH_SECTOR) {
        p = read(context, at, CH_HIGH_SECTOR);
        if (!p || !ch_high_blank(p)) return CH_HIGH_UNKNOWN;
    }
    /* A marked ZERO_BLOCK without its owner above is of no use to anyone. */
    p = read(context, CH_HIGH_ZERO_OFFSET, CH_HIGH_SECTOR);
    if (!p) return CH_HIGH_UNKNOWN;
    const uint32_t marker = ch_high_word(p + CH_HIGH_SECTOR - 4u);
    return marker == 0x3836d91au || marker == 0x3836d91bu || ch_high_blank(p) ?
           CH_HIGH_EMPTY : CH_HIGH_UNKNOWN;
}

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
static inline const uint8_t *ch_high_xip_read(void *context, uint32_t offset, size_t size) {
    (void)context; (void)size;
    return (const uint8_t *)(uintptr_t)(0x10000000u + offset);
}
static inline ch_high_kind_t ch_high_identify_flash(void) {
    return ch_high_identify(ch_high_xip_read, NULL);
}
#endif
#endif
