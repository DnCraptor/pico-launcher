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

#endif
