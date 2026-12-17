/* Host: cc -DNO_PICO_PLATFORM -DPICO_RP2040=0 -I src \
 *   -I "$PICO_SDK_PATH/src/rp2_common/boot_bootrom_headers/include" \
 *   tests/resident_direct_boot_test.c -o direct-test && ./direct-test */
#include <assert.h>
#define _u(x) x##u // SDK platform integer literal macro for host build
#include "resident_direct_boot.h"
#include <stdio.h>
#define APP CH_INSTALL_XIP_BASE
#define MENU (APP + 0x2001)
#define BUNDLE (APP + 0x80000)

static uint32_t low[CH_BUNDLE_SECTOR_SIZE / 4];
static bool match(bool valid, uint8_t type, int8_t part, uint8_t flags, uint32_t update,
                  uint32_t base, uint32_t vectors, uint32_t menu) {
    return ch_direct_boot_matches(valid, type, part, flags, update, base, vectors,
                                  (const uint8_t *)low, BUNDLE, menu);
}
int main(void) {
    low[0] = 0x20082000; low[1] = APP + 0x1001;
    ch_launcher_abi_v1 abi = {CH_LAUNCHER_MAGIC0, CH_LAUNCHER_MAGIC1, 1, 32,
        CH_LAUNCHER_CAP_MENU | CH_LAUNCHER_CAP_OWNER_HANDOFF, MENU, 0, 0};
    memcpy((uint8_t *)low + CH_LAUNCHER_ABI_OFFSET, &abi, sizeof abi);
    assert(match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(match(true, BOOT_TYPE_FLASH_UPDATE, BOOT_PARTITION_NONE, 0, APP, APP, APP, MENU));
    assert(match(true, BOOT_TYPE_FLASH_UPDATE, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(!match(false, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL | BOOT_TYPE_CHAINED_FLAG, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_PC_SP, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_RAM_IMAGE, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT1, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_WINDOW, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, 0, 0, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, BOOT_TBYB_AND_UPDATE_FLAG_BUY_PENDING, 0, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_FLASH_UPDATE, BOOT_PARTITION_SLOT0, 0, APP+0x10000, APP, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP+0x10000, APP, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP+0x10000, MENU));
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU+2));
    low[1] = CH_RESIDENT_ABI_ADDRESS + 0x201;
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    low[1] = APP + 0x1001;
    low[CH_LAUNCHER_ABI_OFFSET/4] = 0;
    assert(!match(true, BOOT_TYPE_NORMAL, BOOT_PARTITION_SLOT0, 0, 0, APP, APP, MENU));
    puts("direct boot: normal/flash update; external, partitioned, relocated, pending, active and invalid images rejected");
}
