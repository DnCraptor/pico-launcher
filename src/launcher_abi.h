#ifndef CLASSIC_HANDHELDS_LAUNCHER_ABI_H
#define CLASSIC_HANDHELDS_LAUNCHER_ABI_H

#include <stdint.h>

/* On-flash wire format, not a table of callable functions in launcher context.
 * The first application sector must reserve this page in its linker script.
 * The legacy image base is 0x10010000, the normal base is 0x10000000.
 * The final word of the sector belongs to the existing ZERO_BLOCK protocol.
 */
#define CH_LAUNCHER_ABI_OFFSET 0xF00u
#define CH_LAUNCHER_MAGIC0 0x414C4843u /* CHLA */
#define CH_LAUNCHER_MAGIC1 0x31494241u /* ABI1 */
#define CH_LAUNCHER_ABI_VERSION 1u
#define CH_LAUNCHER_CAP_MENU 1u
#define CH_LAUNCHER_CAP_BUNDLED_HIGH 2u
#define CH_LAUNCHER_CAP_OWNER_HANDOFF 4u

typedef struct ch_launcher_abi_v1 {
    uint32_t magic0;
    uint32_t magic1;
    uint32_t version;
    uint32_t size;
    uint32_t capabilities;
    uint32_t menu_entry;         /* application context only; Thumb address */
    uint32_t associations;       /* application-context table; not dereferenced by P1 */
    uint32_t association_count;
} ch_launcher_abi_v1;

/* Resident descriptor (RP2350 P2), separate from application ABI v1.
 * The linker emits this at the first address of the high FLASH region.
 * Keep the constants in sync with memmap.ld.in. */
#define CH_RESIDENT_ABI_ADDRESS 0x10FC0000u
#define CH_RESIDENT_MAGIC0 0x524C4843u /* CHLR */
#define CH_RESIDENT_MAGIC1 0x32494241u /* ABI2 */
#define CH_RESIDENT_VERSION 2u

typedef struct ch_resident_abi_v2 {
    uint32_t magic0;
    uint32_t magic1;
    uint32_t version;
    uint32_t size;
    uint32_t text_start;
    uint32_t text_end;
} ch_resident_abi_v2;

/* Compatibility check, not sufficient on its own to establish execution
 * mode. Caller must first identify standalone/resident-owned execution. */
static inline int ch_resident_abi_matches(const ch_resident_abi_v2 *abi,
                                          uint32_t active_reset) {
    return abi->magic0 == CH_RESIDENT_MAGIC0 && abi->magic1 == CH_RESIDENT_MAGIC1 &&
           abi->version == CH_RESIDENT_VERSION && abi->size == sizeof(*abi) &&
           abi->text_start >= CH_RESIDENT_ABI_ADDRESS + sizeof(*abi) &&
           abi->text_end <= 0x11000000u && abi->text_start < abi->text_end &&
           (active_reset & 1u) && (active_reset & ~1u) >= abi->text_start &&
           (active_reset & ~1u) < abi->text_end;
}

#endif
