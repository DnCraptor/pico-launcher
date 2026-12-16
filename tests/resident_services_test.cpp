#include "../src/resident_services.h"
#include "ff.h"
#include <cassert>
#include <cstddef>
#include <cstring>
#include <cstdio>

static uint32_t core;
static unsigned kb_init, kb_poll, pad_init, pad_poll, mounts, unmounts;
static bool mount_fail, unmount_fail, blocked;
static FATFS *registered;
static uint8_t density = 0x16;
uint32_t get_core_num() { return core; }
uint32_t clock_get_hz(int) { return 252000000; }
bool nespad_begin(uint32_t khz, uint8_t, uint8_t, uint8_t) { assert(khz == 252000); ++pad_init; return true; }
void nespad_read() { ++pad_poll; }
extern "C" void keyboard_init() { ++kb_init; }
extern "C" void keyboard_task() { ++kb_poll; }
extern "C" void ui_input_handle_scancode(uint32_t) {}
extern "C" bool ui_input_is_blocked() { return blocked; }
extern "C" bool handleScancode(uint32_t);
FRESULT f_mount(FATFS *p, const char *name, int immediate) {
    assert(!strcmp(name, "SD"));
    if (p) { assert(immediate == 1); ++mounts; registered = p; return mount_fail ? FR_DISK_ERR : FR_OK; }
    assert(immediate == 0); ++unmounts;
    if (unmount_fail) return FR_DISK_ERR;
    registered = nullptr; return FR_OK;
}
void flash_do_cmd(const uint8_t *tx, uint8_t *rx, size_t n) {
    assert(n == 4 && tx[0] == 0x9f); rx[1] = 0xef; rx[2] = 0x40; rx[3] = density;
}
int main() {
    ch_services_gamepad_poll(); assert(pad_poll == 0);
    ch_services_input_init(); ch_services_input_init(); assert(kb_init == 1 && pad_init == 1);
    ch_services_keyboard_poll();
#ifdef HID
    assert(kb_poll == 1);
#else
    assert(kb_poll == 0);
#endif
    ch_services_gamepad_poll(); assert(pad_poll == 1);
    ch_services_gamepad_use_core1(); ch_services_gamepad_poll(); assert(pad_poll == 1);
    core = 1; ch_services_gamepad_poll(); assert(pad_poll == 2);
    handleScancode(0x50); assert(ch_services::input == 0x50);
    handleScancode(0xc8); assert(ch_services::input == 0x50);
    handleScancode(0xd0); assert(!ch_services::input);
    handleScancode(0x1c); blocked = true; handleScancode(0x20); assert(!ch_services::input);
    mount_fail = true; assert(!ch_services_sd_mount() && !registered && mounts == 1 && unmounts == 1);
    mount_fail = false; assert(ch_services_sd_mount() && registered); FATFS *same = registered;
    assert(ch_services_sd_mount() && registered == same && mounts == 2);
    unmount_fail = true; assert(!ch_services_sd_unmount() && registered == same);
    unmount_fail = false; assert(ch_services_sd_unmount() && !registered);
    assert(ch_services_sd_unmount() && unmounts == 3);
    assert(ch_services_sd_mount() && registered == same);
    assert(ch_services_flash_capacity_locked() == (4u << 20)); density = 0xff;
    assert(ch_services_flash_capacity_locked() == 0);
    puts("resident_services_test: OK");
}
