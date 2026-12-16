#ifndef CH_RESIDENT_BUNDLE_H
#define CH_RESIDENT_BUNDLE_H

#include <stddef.h>
#include <stdint.h>
#include "launcher_abi.h"

/* P2.3 installation payload; NOT an executable or an instruction to install.
 * Wire format is little-endian, defined together with tools/resident_bundle.py.
 * Boot header is a template for later validation, never a sector to program.
 * No allocation, no writes to flash/PSRAM. */
#define CH_BUNDLE_MAGIC 0x49424843u /* CHBI */
#define CH_BUNDLE_VERSION 1u
#define CH_BUNDLE_HEADER_SIZE 64u
#define CH_BUNDLE_SECTOR_SIZE 4096u
#define CH_BUNDLE_HIGH_MAX (256u * 1024u)
#define CH_BUNDLE_MAX (CH_BUNDLE_HIGH_MAX + 2u * CH_BUNDLE_SECTOR_SIZE)
#define CH_BUNDLE_HID 1u
#define CH_BUNDLE_INSTALLABLE 1u /* word 14, formerly reserved zero */

enum { CH_BUNDLE_M1P2 = 1, CH_BUNDLE_M2P2, CH_BUNDLE_Z0P2, CH_BUNDLE_PCP2 };
enum { CH_BUNDLE_HDMI = 1, CH_BUNDLE_VGA, CH_BUNDLE_TV,
       CH_BUNDLE_SOFTTV, CH_BUNDLE_ST7789, CH_BUNDLE_ILI9341 };

typedef struct ch_bundle_view {
    const uint8_t *high_data, *boot_template;
    uint32_t high_size, boot_size, total_size;
    uint32_t profile, video, flags, flash_kib;
    uint32_t initial_msp, reset, activation;
} ch_bundle_view_t;

#ifdef __cplusplus
extern "C" {
#endif
/* Linker symbols exist only in a bundled application. */
extern const uint8_t __ch_resident_bundle_start__[], __ch_resident_bundle_end__[];
#ifdef __cplusplus
}
#endif

static inline uint32_t ch_bundle_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint32_t ch_bundle_crc32(const uint8_t *p, size_t n) {
    uint32_t crc = 0xffffffffu;
    while (n--) {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* Validate before trusting any payload addresses or sizes. This checks image
 * integrity, not physical flash geometry, active boot ownership, ABI safety,
 * authenticity or whether installation is permitted. The caller must do those
 * checks separately. On failure the output is unchanged. */
static inline int ch_bundle_validate(const uint8_t *p, size_t available,
                                     ch_bundle_view_t *out) {
    if (!p || !out || available < CH_BUNDLE_HEADER_SIZE) return 0;
    if (ch_bundle_le32(p) != CH_BUNDLE_MAGIC ||
        ch_bundle_le32(p + 4) != CH_BUNDLE_VERSION ||
        ch_bundle_le32(p + 8) != CH_BUNDLE_HEADER_SIZE ||
        ch_bundle_le32(p + 16) != CH_RESIDENT_ABI_ADDRESS ||
        ch_bundle_le32(p + 56) > CH_BUNDLE_INSTALLABLE ||
        ch_bundle_crc32(p, 60) != ch_bundle_le32(p + 60)) return 0;
    const uint32_t total = ch_bundle_le32(p + 12), high = ch_bundle_le32(p + 20);
    const uint32_t boot_off = ch_bundle_le32(p + 28), boot = ch_bundle_le32(p + 32);
    const uint32_t profile = ch_bundle_le32(p + 40), video = ch_bundle_le32(p + 44);
    const uint32_t flags = ch_bundle_le32(p + 48), kib = ch_bundle_le32(p + 52);
    if (total > available || total > CH_BUNDLE_MAX || (total & 4095u) ||
        high < 132u || high > CH_BUNDLE_HIGH_MAX ||
        boot_off != ((CH_BUNDLE_HEADER_SIZE + high + 3u) & ~3u) ||
        boot < 8u || boot > CH_BUNDLE_SECTOR_SIZE || boot_off > total ||
        boot > total - boot_off || total != ((boot_off + boot + 4095u) & ~4095u) ||
        profile < 1u || profile > 4u || video < 1u || video > 6u ||
        (profile == CH_BUNDLE_PCP2 && video != CH_BUNDLE_HDMI) || flags > 1u ||
        kib < 1024u || kib > 16384u || (kib & (kib - 1u))) return 0;
    const uint8_t *image = p + CH_BUNDLE_HEADER_SIZE, *header = p + boot_off;
    if (ch_bundle_crc32(image, high) != ch_bundle_le32(p + 24) ||
        ch_bundle_crc32(header, boot) != ch_bundle_le32(p + 36)) return 0;
    const uint32_t msp = ch_bundle_le32(header), reset = ch_bundle_le32(header + 4);
    const uint32_t text_start = ch_bundle_le32(image + 16), text_end = ch_bundle_le32(image + 20);
    if (ch_bundle_le32(image) != CH_RESIDENT_MAGIC0 ||
        ch_bundle_le32(image + 4) != CH_RESIDENT_MAGIC1 ||
        ch_bundle_le32(image + 8) != CH_RESIDENT_VERSION ||
        ch_bundle_le32(image + 12) != 24u ||
        text_start < CH_RESIDENT_ABI_ADDRESS + 24u || text_start >= text_end ||
        text_end > CH_RESIDENT_ABI_ADDRESS + high || !(reset & 1u) ||
        (reset & ~1u) < text_start || (reset & ~1u) >= text_end ||
        msp <= 0x20000000u || msp > 0x20082000u || (msp & 7u) ||
        ch_bundle_le32(image + 24) != 0x54524843u ||
        ch_bundle_le32(image + 28) != 1u || ch_bundle_le32(image + 32) != 108u ||
        ch_bundle_le32(image + 36) != 1u ||
        ch_bundle_le32(image + 40) != CH_RESIDENT_ABI_ADDRESS ||
        ch_bundle_le32(image + 44) != CH_RESIDENT_ABI_ADDRESS + high) return 0;
    ch_bundle_view_t view = {image, header, high, boot, total,
                            profile, video, flags, kib, msp, reset, ch_bundle_le32(p + 56)};
    *out = view;
    return 1;
}
#endif
