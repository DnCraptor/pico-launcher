#ifndef CH_RESIDENT_DIRECT_BOOT_H
#define CH_RESIDENT_DIRECT_BOOT_H

#include "resident_install.h"
#include "boot/bootrom_constants.h"

#if defined(PICO_RP2040) && PICO_RP2040
/* RP2040: no ROM boot record. Direct means the bootrom ran this image's own
 * SDK BOOT2 from sector zero: CRC valid, vectoring to 0x10000100 and to no
 * other XIP address (an installed resident's BOOT2 vectors to 0x10FC0100,
 * another loader's to its own code). Call only without an owner token. */
static inline bool ch_direct_boot_matches_p1(uint32_t image_start,
        uint32_t vectors_start, const uint8_t *low, uint32_t bundle_start,
        uint32_t menu_entry) {
    if (image_start != CH_INSTALL_XIP_BASE ||
        vectors_start != CH_INSTALL_XIP_BASE + CH_INSTALL_VECTOR_OFFSET || !low ||
        !ch_bundle_boot2_valid(low) || ch_bundle_boot2_foreign(low) ||
        !ch_bundle_boot2_has_word(low, CH_INSTALL_XIP_BASE + CH_INSTALL_VECTOR_OFFSET) ||
        !ch_install_direct_vector_valid(low + CH_INSTALL_VECTOR_OFFSET,
            ch_bundle_le32(low + CH_INSTALL_VECTOR_OFFSET + 4), bundle_start))
        return false;
    ch_launcher_abi_v1 abi;
    memcpy(&abi, low + CH_LAUNCHER_ABI_OFFSET, sizeof abi);
    return abi.magic0 == CH_LAUNCHER_MAGIC0 && abi.magic1 == CH_LAUNCHER_MAGIC1 &&
           abi.version == CH_LAUNCHER_ABI_VERSION && abi.size == sizeof abi &&
           (abi.capabilities & CH_LAUNCHER_CAP_OWNER_HANDOFF) &&
           (menu_entry & 1u) && menu_entry >= CH_INSTALL_XIP_BASE &&
           (menu_entry & ~1u) < bundle_start && abi.menu_entry == menu_entry;
}
#else
/* RP2350: establish direct boot from the captured ROM boot info and the
 * current application's low image. Do not read any high flash signature.
 * A partition, chained image, pending TBYB image or unknown ROM state is
 * never permission to replace the boot owner. */
static inline bool ch_direct_boot_matches(bool info_valid, uint8_t boot_type,
        int8_t partition, uint8_t update_flags, uint32_t update_base,
        uint32_t image_start, uint32_t vectors_start, const uint8_t *low,
        uint32_t bundle_start, uint32_t menu_entry) {
    if (!info_valid ||
        (partition != BOOT_PARTITION_NONE && partition != BOOT_PARTITION_SLOT0) ||
        (update_flags & BOOT_TBYB_AND_UPDATE_FLAG_BUY_PENDING) ||
        (boot_type != BOOT_TYPE_NORMAL &&
         (boot_type != BOOT_TYPE_FLASH_UPDATE ||
          (update_base != CH_INSTALL_XIP_BASE && update_base != 0))) ||
        image_start != CH_INSTALL_XIP_BASE || vectors_start != CH_INSTALL_XIP_BASE ||
        !low || !ch_install_direct_vector_valid(low, ch_bundle_le32(low + 4), bundle_start))
        return false;
    ch_launcher_abi_v1 abi;
    memcpy(&abi, low + CH_LAUNCHER_ABI_OFFSET, sizeof abi);
    return abi.magic0 == CH_LAUNCHER_MAGIC0 && abi.magic1 == CH_LAUNCHER_MAGIC1 &&
           abi.version == CH_LAUNCHER_ABI_VERSION && abi.size == sizeof abi &&
           (abi.capabilities & CH_LAUNCHER_CAP_OWNER_HANDOFF) &&
           (menu_entry & 1u) && menu_entry >= CH_INSTALL_XIP_BASE &&
           (menu_entry & ~1u) < bundle_start && abi.menu_entry == menu_entry;
}
#endif
#endif
