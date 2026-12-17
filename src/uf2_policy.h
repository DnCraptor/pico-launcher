#ifndef CLASSIC_HANDHELDS_UF2_POLICY_H
#define CLASSIC_HANDHELDS_UF2_POLICY_H

#include <stdint.h>
#include "launcher_abi.h"

namespace uf2_policy {
constexpr uint32_t xip_base = 0x10000000u;
constexpr uint32_t xip_size = 16u << 20;
constexpr uint32_t reserved_size = 260u << 10;
constexpr uint32_t zero_offset = xip_size - reserved_size;
constexpr uint32_t family_rp2040 = 0xe48bff56u;
constexpr uint32_t family_arm_s = 0xe48bff59u;
constexpr uint32_t family_absolute = 0xe48bff57u;
constexpr uint32_t family_present = 0x2000u;
constexpr uint32_t not_main_flash = 1u;

/* Standard JEDEC capacity encoding: 2^N bytes. Unknown parts fail closed. */
inline uint32_t capacity(uint8_t manufacturer, uint8_t type, uint8_t density) {
    if (!manufacturer || manufacturer == 0xff || !type || type == 0xff ||
        density < 0x14 || density > 0x18)
        return 0;
    return 1u << density;
}

enum class action { reject, skip, reserved, program };

inline bool is_absolute_workaround(uint32_t addr, uint32_t flags, uint32_t family,
                                   uint32_t expected_family = family_arm_s) {
    return expected_family == family_arm_s && addr == xip_base + xip_size - 256u && (flags & family_present) &&
           family == family_absolute;
}

inline action classify(uint32_t addr, uint32_t payload, uint32_t flags,
                       uint32_t family, uint32_t flash_size, uint32_t expected_family = family_arm_s) {
    if (flash_size <= reserved_size || flash_size > xip_size || !payload || payload > 476u)
        return action::reject;
    if (flags & not_main_flash)
        return action::skip;
    if (payload != 256u || (addr & 255u) || addr < xip_base ||
        addr - xip_base >= xip_size)
        return action::reject;
    const uint32_t offset = addr - xip_base;
    /* picotool's RP2350 absolute workaround block is not application data. */
    if (is_absolute_workaround(addr, flags, family, expected_family))
        return action::skip;
    if ((flags & family_present) && family != expected_family)
        return action::reject;
    /* Only an explicitly tagged bundle may supply these logical pages. */
    if (offset >= zero_offset)
        return action::reserved;
    /* Never allow ordinary pages to alias the resident loader or ZERO_BLOCK. */
    if (offset >= flash_size - reserved_size)
        return action::reject;
    return action::program;
}

inline bool valid_abi(const ch_launcher_abi_v1 &abi) {
    return abi.magic0 == CH_LAUNCHER_MAGIC0 && abi.magic1 == CH_LAUNCHER_MAGIC1 &&
           abi.version == CH_LAUNCHER_ABI_VERSION && abi.size == sizeof(abi);
}
}
#endif
