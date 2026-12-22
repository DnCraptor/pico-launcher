#ifndef CH_RESIDENT_ACTIVATE_H
#define CH_RESIDENT_ACTIVATE_H

#include "resident_install.h"

/* Explicit second installation phase. Sector replacement must erase and
 * program a complete 4 KiB SRAM snapshot without executing from the sector
 * being replaced, even between the two SDK calls. Never use the staging
 * erase/page callbacks separately for sector zero. */
typedef bool (*ch_install_replace_t)(void *context, uint32_t physical_sector,
                                    const uint8_t *sram_sector);

static inline void ch_install_put32(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(n >> (8u * i));
}

/* Only an ordinary, unsigned SDK 2.2.0 RP2350 ARM secure vector boot.
 * The first IMAGE_DEF may contain a version item, but not an explicit entry,
 * VTOR, load map, TBYB, signature or hash. Require the simple SDK end-block
 * loop as well. This is a deliberately narrow installation contract, not a
 * general picobin decoder. Constants: SDK boot/picobin.h and pico_crt0
 * embedded_{start,end}_block.inc.S. */
static inline bool ch_install_vector_boot(const ch_install_request_t *r,
                                          const ch_install_io_t *io,
                                          const uint8_t *low) {
    uint32_t start = 0;
    // SDK's IMAGE_DEF follows its vector table and binary-info header,
    // within the first 512 bytes. Later code can contain marker literals
    // (including this very validator); they are not boot metadata.
    for (uint32_t i = 8u; i < 512u; i += 4u) {
        if (ch_bundle_le32(low + i) == 0xffffded3u) {
            start = i;
            break;
        }
    }
    if (!start || ch_bundle_le32(low + start + 4u) != 0x10210142u)
        return false;
    uint32_t pos = start + 8u, items = 1u;
    if (ch_bundle_le32(low + pos) == 0x00000248u) {
        pos += 8u; items += 2u;
    }
    if (pos > CH_BUNDLE_SECTOR_SIZE - 12u ||
        ch_bundle_le32(low + pos) != ((items << 8) | 0xffu) ||
        ch_bundle_le32(low + pos + 8u) != 0xab123579u)
        return false;
    const uint32_t delta = ch_bundle_le32(low + pos + 4u);
    const uint32_t end = start + delta;
    // Flash end metadata must be outside the reclaimable bundle.
    if ((delta & 3u) || end < start || end < r->bundle_end - CH_INSTALL_XIP_BASE ||
        end > r->image_end - CH_INSTALL_XIP_BASE - 20u)
        return false;
    const uint8_t *tail = io->read(io->context, end, 20u);
    return tail && ch_bundle_le32(tail) == 0xffffded3u &&
           ch_bundle_le32(tail + 4u) == 0x000001feu &&
           ch_bundle_le32(tail + 8u) == 0x000001ffu &&
           ch_bundle_le32(tail + 12u) == start - end &&
           ch_bundle_le32(tail + 16u) == 0xab123579u;
}

/* One caller-owned sector, allocated in internal SRAM (not PSRAM or a
 * default 2 KiB stack). DIRECT must be positively confirmed by integration.
 * EXTERNAL/ACTIVE keep the staging API's no-write/no-bundle-read behavior.
 * Only a subsequent, positively identified RESIDENT boot may reclaim. */
static inline ch_install_result_t ch_install_activate(const ch_install_request_t *r,
        const ch_install_io_t *io, ch_install_replace_t replace, uint32_t *sector_words) {
    if (!r || r->owner != CH_INSTALL_DIRECT)
        return ch_install_stage(r, io);
    if (!ch_install_layout_valid(r) || !ch_install_capacity_valid(r->flash_bytes) ||
        r->image_end > CH_INSTALL_XIP_BASE + r->flash_bytes - CH_INSTALL_RESERVED ||
        !io || !io->read || !replace || !sector_words || ((uintptr_t)sector_words & 3u))
        return CH_INSTALL_INVALID;

    const uint8_t *low = io->read(io->context, 0, CH_BUNDLE_SECTOR_SIZE);
    const uint32_t bundle_size = r->bundle_end - r->bundle_start;
    const uint8_t *bundle = io->read(io->context, r->bundle_start - CH_INSTALL_XIP_BASE,
                                     bundle_size);
    ch_bundle_view_t view;
    if (!low || !ch_install_direct_vector_valid(low + CH_INSTALL_VECTOR_OFFSET, r->app_reset, r->bundle_start) ||
        !ch_bundle_validate(bundle, bundle_size, &view) ||
        view.activation != CH_BUNDLE_INSTALLABLE ||
        view.initial_msp != ch_bundle_le32(low + CH_INSTALL_VECTOR_OFFSET))
        return CH_INSTALL_INVALID;
#if CH_INSTALL_P1
    /* The application's own SDK BOOT2 (vectoring to 0x10000100), a P1
     * bundle and a resident BOOT2 that differs from it. */
    if (!ch_bundle_profile_p1(view.profile) || !ch_bundle_boot2_valid(low) ||
        ch_bundle_boot2_foreign(low) ||
        !memcmp(low, view.boot_template + 8u, CH_BUNDLE_P1_BOOT2_SIZE))
        return CH_INSTALL_INVALID;
#else
    if (ch_bundle_profile_p1(view.profile) || !ch_install_vector_boot(r, io, low))
        return CH_INSTALL_INVALID;
#endif

    const uint32_t physical_zero = r->flash_bytes - CH_INSTALL_RESERVED;
    const uint8_t *physical = io->read(io->context, physical_zero, CH_BUNDLE_SECTOR_SIZE);
    const uint8_t *archive = io->read(io->context, CH_INSTALL_ZERO_OFFSET, CH_BUNDLE_SECTOR_SIZE);
    if (!physical || !archive || memcmp(physical, archive, CH_BUNDLE_SECTOR_SIZE))
        return CH_INSTALL_INVALID;

    // Reuse the complete staging/preflight/readback implementation.
    const ch_install_result_t staged = ch_install_stage(r, io);
    if (staged != CH_INSTALL_STAGED) return staged;

    uint8_t *sector = (uint8_t *)sector_words;
    memcpy(sector, low, CH_BUNDLE_SECTOR_SIZE);
    const uint32_t original_last = ch_bundle_le32(sector + CH_BUNDLE_SECTOR_SIZE - 4u);
    ch_install_put32(sector + CH_BUNDLE_SECTOR_SIZE - 4u, CH_INSTALL_ARCHIVE_MAGIC);
    if (memcmp(sector, archive, CH_BUNDLE_SECTOR_SIZE) &&
        !replace(io->context, physical_zero, sector))
        return CH_INSTALL_IO_ERROR;
    if (memcmp(sector, physical, CH_BUNDLE_SECTOR_SIZE) ||
        memcmp(sector, archive, CH_BUNDLE_SECTOR_SIZE))
        return CH_INSTALL_IO_ERROR;

    // Commit the low hook LAST. Preserve everything including application
    // MSP, IRQ handlers, IMAGE_DEF, ABI page and original final word.
    ch_install_put32(sector + CH_BUNDLE_SECTOR_SIZE - 4u, original_last);
#if CH_INSTALL_P1
    // P1: the resident's BOOT2 vectors to ch_p1_reset; the application's
    // vector table at 0x100 stays as it is (the resident reads it there).
    memcpy(sector, view.boot_template + 8u, CH_BUNDLE_P1_BOOT2_SIZE);
#else
    ch_install_put32(sector + 4u, view.reset);
#endif
    if (!replace(io->context, 0, sector) || memcmp(sector, low, CH_BUNDLE_SECTOR_SIZE))
        return CH_INSTALL_BOOT_ERROR;
    return CH_INSTALL_ACTIVATED;
}
#endif
