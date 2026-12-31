#ifndef CH_LAUNCHER_UPDATE_H
#define CH_LAUNCHER_UPDATE_H

/* A launcher chosen in the launcher's own browser: the .uf2 of a standalone
 * launcher of the ABI 2 layout (v4 and newer). It is collected in SRAM and
 * checked as a whole here; the flash is written by launcher_update() in
 * main.cpp. No SDK dependencies: tests/launcher_update_test.cpp. */
#include <stddef.h>
#include <string.h>
#include "resident_bundle.h"
#include "resident_high.h"
#include "resident_runtime.h"

#define CH_UPDATE_XIP 0x10000000u
#define CH_UPDATE_PAGE 256u
#define CH_UPDATE_HIGH_MAX (256u * 1024u)
#define CH_UPDATE_ARCHIVE_APP 0x3836d91au

/* The board of a launcher, in its image since v5. The only copy of this
 * text in an image is its own mark. */
#define CH_UPDATE_BOARD_MARK "CH-LAUNCHER-BOARD:"

typedef struct ch_update_image {
    uint8_t *low;       /* the first sector of the flash */
    uint8_t *high;      /* from CH_HIGH_OFFSET on, erased (0xff) before use */
    uint32_t high_capacity, high_size;
    uint32_t low_pages;
} ch_update_image_t;

/* One 256-byte page. false: this is not a page of a launcher. */
static inline bool ch_update_add(ch_update_image_t *image, uint32_t address, const uint8_t *data) {
    if (address < CH_UPDATE_XIP || address - CH_UPDATE_XIP >= CH_HIGH_XIP_END ||
        (address & (CH_UPDATE_PAGE - 1u)))
        return false;
    const uint32_t offset = address - CH_UPDATE_XIP;
    if (offset < CH_HIGH_SECTOR) {
        memcpy(image->low + offset, data, CH_UPDATE_PAGE);
        image->low_pages |= 1u << (offset / CH_UPDATE_PAGE);
        return true;
    }
    if (offset < CH_HIGH_ZERO_OFFSET) return false; /* an ordinary firmware */
    if (offset < CH_HIGH_OFFSET) return true;       /* its empty archive sector: ours stays */
    const uint32_t at = offset - CH_HIGH_OFFSET;
    if (at != image->high_size || at + CH_UPDATE_PAGE > image->high_capacity) return false;
    memcpy(image->high + at, data, CH_UPDATE_PAGE);
    image->high_size = at + CH_UPDATE_PAGE;
    return true;
}

/* The complete image: descriptor, layout and start of this chip's launcher. */
static inline bool ch_update_valid(const ch_update_image_t *image, bool rp2040) {
    ch_resident_abi_v2 abi;
    ch_runtime_layout_v1 layout;
    if (!(image->low_pages & 1u) || image->high_size < CH_HIGH_SECTOR ||
        !ch_high_is_launcher(image->high) ||
        ch_high_word(image->high + CH_HIGH_MOS_OWNER_OFFSET) == CH_HIGH_MOS_OWNER_MAGIC)
        return false;
    memcpy(&abi, image->high, sizeof abi);
    memcpy(&layout, image->high + sizeof abi, sizeof layout);
    const uint32_t end = CH_RESIDENT_ABI_ADDRESS + image->high_size;
    if (!ch_runtime_layout_valid(&layout) || layout.flash_end > end ||
        end - layout.flash_end >= CH_UPDATE_PAGE || abi.text_end > layout.flash_end ||
        (layout.scratch_x_start == 0x20040000u) != rp2040)
        return false;
    if (rp2040) /* BOOT2 starts the image at the top of the flash */
        return ch_bundle_boot2_valid(image->low) &&
               ch_bundle_boot2_has_word(image->low, CH_RESIDENT_ABI_ADDRESS + 0x100u) &&
               ch_bundle_boot2_has_word(image->low, CH_RESIDENT_ABI_ADDRESS + 0x201u) &&
               ch_resident_abi_matches(&abi, CH_RESIDENT_ABI_ADDRESS + 0x201u);
    const uint32_t msp = ch_bundle_le32(image->low);
    if (msp <= 0x20000000u || msp > 0x20082000u || (msp & 7u) || (image->low_pages & 3u) != 3u ||
        !ch_resident_abi_matches(&abi, ch_bundle_le32(image->low + 4u)))
        return false;
    for (uint32_t i = 8u; i < 512u; i += 4u) /* the boot ROM's block loop */
        if (ch_bundle_le32(image->low + i) == 0xffffded3u) return true;
    return false;
}

/* mark: CH_UPDATE_BOARD_MARK "<board>" of the running launcher.
 * 1: the same board, -1: another one, 0: the image does not say (v4). */
static inline int ch_update_board(const ch_update_image_t *image, const char *mark) {
    const size_t prefix = sizeof(CH_UPDATE_BOARD_MARK) - 1u, whole = strlen(mark) + 1u;
    for (uint32_t i = 0; i + whole <= image->high_size; ++i)
        if (image->high[i] == (uint8_t)mark[0] && !memcmp(image->high + i, mark, prefix))
            return memcmp(image->high + i, mark, whole) ? -1 : 1;
    return 0;
}

/* The first sector of the flash after the update, in place of image->low.
 * An application stays installed: its sector gets only the new start of the
 * launcher (RP2040: BOOT2, RP2350: the reset vector). own (one sector): the
 * application's sector with its own start, from the archive.
 * true: own is valid. Written before anything else, it lets the application
 * start by itself if the update is cut short. */
static inline bool ch_update_first_sector(ch_update_image_t *image, const uint8_t *flash_low,
                                          const uint8_t *archive, bool rp2040, uint8_t *own) {
    if (ch_bundle_le32(archive + CH_HIGH_SECTOR - 4u) != CH_UPDATE_ARCHIVE_APP)
        return false; /* no application in the first sector: the launcher's own one */
    const uint32_t from = rp2040 ? 0u : 4u, to = rp2040 ? CH_BUNDLE_P1_BOOT2_SIZE : 8u;
    memcpy(own, flash_low, CH_HIGH_SECTOR);
    memcpy(own + from, image->low + from, to - from);
    memcpy(image->low, own, CH_HIGH_SECTOR);
    memcpy(own + from, archive + from, to - from);
    return !memcmp(own, archive, CH_HIGH_SECTOR - 4u) &&
           (!rp2040 || (ch_bundle_boot2_valid(own) && !ch_bundle_boot2_foreign(own)));
}
#endif
