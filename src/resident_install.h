#ifndef CH_RESIDENT_INSTALL_H
#define CH_RESIDENT_INSTALL_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "resident_bundle.h"
#include "resident_high.h"

/* Phase 1 of installation. No boot-sector or ZERO_BLOCK writes. The caller
 * must positively establish the current boot owner before authorizing writes.
 * Do not infer ownership merely from a magic word at a high flash address. */
#define CH_INSTALL_XIP_BASE 0x10000000u
#define CH_INSTALL_XIP_SIZE 0x01000000u
#define CH_INSTALL_RESERVED (260u * 1024u)
#define CH_INSTALL_ZERO_OFFSET (CH_INSTALL_XIP_SIZE - CH_INSTALL_RESERVED)
#define CH_INSTALL_HIGH_OFFSET (CH_RESIDENT_ABI_ADDRESS - CH_INSTALL_XIP_BASE)
#define CH_INSTALL_PAGE 256u
#define CH_INSTALL_ARCHIVE_MAGIC 0x3836d91au
/* RP2040: sector zero begins with the 256-byte BOOT2, the vector table
 * follows it. RP2350: the vector table is at the start of the image. */
#if defined(PICO_RP2040) && PICO_RP2040
#define CH_INSTALL_P1 1
#define CH_INSTALL_VECTOR_OFFSET 256u
#else
#define CH_INSTALL_P1 0
#define CH_INSTALL_VECTOR_OFFSET 0u
#endif

typedef enum ch_install_owner {
    CH_INSTALL_UNKNOWN = 0,
    CH_INSTALL_DIRECT,           /* confirmed direct standalone boot */
    CH_INSTALL_RESIDENT,         /* confirmed active resident boot owner */
    CH_INSTALL_MOS,
    CH_INSTALL_KICKSTARTER
} ch_install_owner_t;

typedef enum ch_install_result {
    CH_INSTALL_DENIED = 0,
    CH_INSTALL_EXTERNAL,        /* no high flash writes */
    CH_INSTALL_ACTIVE,          /* compatible existing boot owner; no writes */
    CH_INSTALL_STAGED,          /* high image verified; NOT activated */
    CH_INSTALL_INVALID,         /* invalid geometry, layout, image, or owner */
    CH_INSTALL_IO_ERROR,        /* staging/archive write failure; low boot unchanged */
    CH_INSTALL_ACTIVATED,       /* low hook verified; reboot required, NOT reclaimable */
    CH_INSTALL_BOOT_ERROR,      /* sector zero write attempted, recovery required */
    CH_INSTALL_OCCUPIED         /* high flash holds someone else's data; no writes */
} ch_install_result_t;

typedef struct ch_install_request {
    ch_install_owner_t owner;
    uint32_t flash_bytes;       /* actual JEDEC capacity, not compile-time size */
    uint32_t bundle_start, bundle_end; /* absolute XIP, sector aligned */
    uint32_t image_end;         /* complete low load image end incl. SDK metadata */
    uint32_t app_reset;         /* expected original Thumb reset of this app */
    uint32_t profile, video, flags; /* resolved build profile; not read from bundle */
    bool overwrite_unknown;     /* the user agreed to lose unidentified high data;
                                   Murmulator OS is never overwritten */
} ch_install_request_t;

/* read returns an XIP mapping (or equivalent read-only host mapping). Mappings
 * must be stable across callbacks; their contents may change after writes.
 * In particular, the disjoint low bundle remains readable after each write.
 * Write callbacks take PHYSICAL
 * offsets, always within the actual chip size, and return only once XIP is
 * restored. Caller excludes all other flash users and interrupts as needed. */
typedef struct ch_install_io {
    void *context;
    const uint8_t *(*read)(void *context, uint32_t offset, size_t size);
    bool (*erase)(void *context, uint32_t physical_sector);
    bool (*program)(void *context, uint32_t physical_page, const uint8_t *sram);
} ch_install_io_t;

/* Only the positively identified external/active cases may drop the bundle.
 * STAGED and ACTIVATED must keep it until a confirmed subsequent RESIDENT boot.
 * The app still owns all ROM placement and must protect other live sectors. */
static inline bool ch_install_can_reclaim(ch_install_result_t result) {
    return result == CH_INSTALL_EXTERNAL || result == CH_INSTALL_ACTIVE;
}

static inline bool ch_install_layout_valid(const ch_install_request_t *r) {
    return r->bundle_start >= CH_INSTALL_XIP_BASE + CH_BUNDLE_SECTOR_SIZE &&
           r->bundle_start < r->bundle_end &&
           !(r->bundle_start & (CH_BUNDLE_SECTOR_SIZE - 1u)) &&
           !(r->bundle_end & (CH_BUNDLE_SECTOR_SIZE - 1u)) &&
           r->bundle_end - r->bundle_start <= CH_BUNDLE_MAX &&
           r->bundle_end <= r->image_end &&
           r->image_end <= CH_INSTALL_XIP_BASE + CH_INSTALL_XIP_SIZE;
}

static inline bool ch_install_capacity_valid(uint32_t n) {
    return n >= (1u << 20) && n <= CH_INSTALL_XIP_SIZE && !(n & (n - 1u));
}

static inline bool ch_install_direct_vector_valid(const uint8_t *v,
                                                    uint32_t reset,
                                                    uint32_t bundle_start) {
    if (!v || !(reset & 1u) || (reset & ~1u) < CH_INSTALL_XIP_BASE ||
        (reset & ~1u) >= bundle_start || ch_bundle_le32(v + 4) != reset)
        return false;
    const uint32_t msp = ch_bundle_le32(v);
    return msp > 0x20000000u && msp <= 0x20082000u && !(msp & 7u);
}

/* Check current boot hook plus archived original application. Do not
 * parse the low bundle here: it may already have been replaced by a ROM.
 * `vector` is the whole low sector. */
static inline bool ch_install_active_valid(const ch_install_request_t *r,
                                            const ch_install_io_t *io,
                                            const uint8_t *vector) {
    const uint8_t *high = io->read(io->context, CH_INSTALL_HIGH_OFFSET, 24u);
    const uint8_t *archive = io->read(io->context, CH_INSTALL_ZERO_OFFSET,
                                      CH_BUNDLE_SECTOR_SIZE);
    if (!high || !archive || !vector) return false;
    ch_resident_abi_v2 abi;
    memcpy(&abi, high, sizeof(abi));
#if CH_INSTALL_P1
    /* P1: the resident's BOOT2 replaced the application's, which is kept in
     * the archive; the rest of the sector is unchanged. */
    return ch_resident_abi_matches(&abi, CH_RESIDENT_ABI_ADDRESS + 0x201u) &&
           ch_bundle_le32(archive + CH_BUNDLE_SECTOR_SIZE - 4u) == CH_INSTALL_ARCHIVE_MAGIC &&
           ch_install_direct_vector_valid(archive + CH_INSTALL_VECTOR_OFFSET, r->app_reset, r->bundle_start) &&
           memcmp(vector, archive, CH_INSTALL_VECTOR_OFFSET) &&
           !memcmp(vector + CH_INSTALL_VECTOR_OFFSET, archive + CH_INSTALL_VECTOR_OFFSET,
                   CH_BUNDLE_SECTOR_SIZE - CH_INSTALL_VECTOR_OFFSET - 4u);
#else
    return ch_resident_abi_matches(&abi, ch_bundle_le32(vector + 4)) &&
           ch_bundle_le32(archive + CH_BUNDLE_SECTOR_SIZE - 4u) == CH_INSTALL_ARCHIVE_MAGIC &&
           ch_install_direct_vector_valid(archive, r->app_reset, r->bundle_start) &&
           !memcmp(vector, archive, 4u) &&
           !memcmp(vector + 8u, archive + 8u, CH_BUNDLE_SECTOR_SIZE - 12u);
#endif
}

static inline uint8_t ch_install_expected(const ch_bundle_view_t *view, uint32_t n) {
    return n < view->high_size ? view->high_data[n] : 0xffu;
}

static inline bool ch_install_sector_matches(const ch_bundle_view_t *view,
                                               uint32_t n, const uint8_t *sector) {
    if (!sector) return false;
    for (uint32_t i = 0; i < CH_BUNDLE_SECTOR_SIZE; ++i)
        if (sector[i] != ch_install_expected(view, n + i)) return false;
    return true;
}

/* For direct boot, stage the high image using canonical physical offsets and
 * verify its logical high XIP alias after each sector. No retries after a
 * failed write in the same invocation. A later direct boot may retry safely:
 * sector zero, ZERO_BLOCK and the low bundle were never modified. */
static inline ch_install_result_t ch_install_stage(const ch_install_request_t *r,
                                                    const ch_install_io_t *io) {
    if (!r || r->owner == CH_INSTALL_UNKNOWN) return CH_INSTALL_DENIED;
    if (!ch_install_layout_valid(r)) return CH_INSTALL_INVALID;
    if (r->owner == CH_INSTALL_MOS || r->owner == CH_INSTALL_KICKSTARTER)
        return CH_INSTALL_EXTERNAL; /* no reads, no probe, no high access */
    if ((r->owner != CH_INSTALL_DIRECT && r->owner != CH_INSTALL_RESIDENT) ||
        !io || !io->read || !ch_install_capacity_valid(r->flash_bytes) ||
        r->image_end > CH_INSTALL_XIP_BASE + r->flash_bytes - CH_INSTALL_RESERVED)
        return CH_INSTALL_INVALID;

    const uint8_t *vector = io->read(io->context, 0, r->owner == CH_INSTALL_RESIDENT ?
                                     CH_BUNDLE_SECTOR_SIZE : CH_INSTALL_VECTOR_OFFSET + 8u);
    if (r->owner == CH_INSTALL_RESIDENT)
        return ch_install_active_valid(r, io, vector) ? CH_INSTALL_ACTIVE : CH_INSTALL_INVALID;
    if (!io->erase || !io->program || !vector ||
        !ch_install_direct_vector_valid(vector + CH_INSTALL_VECTOR_OFFSET, r->app_reset, r->bundle_start))
        return CH_INSTALL_INVALID;

    const uint32_t bundle_size = r->bundle_end - r->bundle_start;
    const uint8_t *bundle = io->read(io->context, r->bundle_start - CH_INSTALL_XIP_BASE, bundle_size);
    ch_bundle_view_t view;
    if (!ch_bundle_validate(bundle, bundle_size, &view) || view.total_size != bundle_size ||
        view.profile != r->profile || view.video != r->video || view.flags != r->flags ||
        view.flash_kib * 1024u > r->flash_bytes)
        return CH_INSTALL_INVALID;

    const uint32_t physical_high = r->flash_bytes - CH_BUNDLE_HIGH_MAX;
    const uint32_t span = (view.high_size + CH_BUNDLE_SECTOR_SIZE - 1u) & ~(CH_BUNDLE_SECTOR_SIZE - 1u);
    /* Confirm all aliases before the first erase, not merely the first page.
     * A chip/controller with different mapping must fail closed. */
    for (uint32_t n = 0; n < span; n += CH_BUNDLE_SECTOR_SIZE) {
        const uint8_t *physical = io->read(io->context, physical_high + n, CH_BUNDLE_SECTOR_SIZE);
        const uint8_t *logical = io->read(io->context, CH_INSTALL_HIGH_OFFSET + n, CH_BUNDLE_SECTOR_SIZE);
        if (!physical || !logical || memcmp(physical, logical, CH_BUNDLE_SECTOR_SIZE))
            return CH_INSTALL_INVALID;
    }

    /* A direct boot says nothing about the high flash: an OS or data may be
     * there. Only an empty area or our own Resident is ours to write. */
    const ch_high_kind_t kind = ch_high_identify(io->read, io->context);
    if (kind == CH_HIGH_MOS || (kind == CH_HIGH_UNKNOWN && !r->overwrite_unknown))
        return CH_INSTALL_OCCUPIED;

    /* Word alignment for the SDK programming source. Only 256 bytes of
     * scratch SRAM; never pass a pointer into the XIP bundle to flash_program. */
    uint32_t page_words[CH_INSTALL_PAGE / sizeof(uint32_t)];
    uint8_t *page = (uint8_t *)page_words;
    for (uint32_t n = 0; n < span; n += CH_BUNDLE_SECTOR_SIZE) {
        const uint8_t *logical = io->read(io->context, CH_INSTALL_HIGH_OFFSET + n, CH_BUNDLE_SECTOR_SIZE);
        if (ch_install_sector_matches(&view, n, logical)) continue;
        if (!logical || !io->erase(io->context, physical_high + n)) return CH_INSTALL_IO_ERROR;
        for (uint32_t p = 0; p < CH_BUNDLE_SECTOR_SIZE; p += CH_INSTALL_PAGE) {
            bool blank = true;
            for (uint32_t i = 0; i < CH_INSTALL_PAGE; ++i) {
                page[i] = ch_install_expected(&view, n + p + i);
                if (page[i] != 0xffu) blank = false;
            }
            if (!blank && !io->program(io->context, physical_high + n + p, page))
                return CH_INSTALL_IO_ERROR;
        }
        const uint8_t *physical = io->read(io->context, physical_high + n, CH_BUNDLE_SECTOR_SIZE);
        logical = io->read(io->context, CH_INSTALL_HIGH_OFFSET + n, CH_BUNDLE_SECTOR_SIZE);
        if (!ch_install_sector_matches(&view, n, physical) ||
            !ch_install_sector_matches(&view, n, logical)) return CH_INSTALL_IO_ERROR;
    }
    // Recheck the complete staged span after the last operation as well.
    for (uint32_t n = 0; n < span; n += CH_BUNDLE_SECTOR_SIZE) {
        const uint8_t *physical = io->read(io->context, physical_high + n, CH_BUNDLE_SECTOR_SIZE);
        const uint8_t *logical = io->read(io->context, CH_INSTALL_HIGH_OFFSET + n, CH_BUNDLE_SECTOR_SIZE);
        if (!ch_install_sector_matches(&view, n, physical) ||
            !ch_install_sector_matches(&view, n, logical)) return CH_INSTALL_IO_ERROR;
    }
    return CH_INSTALL_STAGED;
}
#endif
