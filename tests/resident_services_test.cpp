#include "../src/resident_services.h"
#include "ff.h"
#include <cassert>
#include <cstddef>
#include <cstring>
#include <cstdio>

static uint32_t core;
static unsigned kb_init, kb_prepare, kb_poll, pad_init, pad_poll, mounts, unmounts;
static unsigned kb_reclock, pad_reclock, sd_reclock, input_multicore;
static bool mount_fail, unmount_fail, blocked;
static FATFS *registered;
static uint8_t density = 0x16;
uint32_t get_core_num() { return core; }
uint32_t clock_get_hz(int) { return 252000000; }
bool nespad_begin(uint32_t khz, uint8_t, uint8_t, uint8_t) { assert(khz == 252000); ++pad_init; return true; }
uint32_t nespad_state, nespad_state2;
static uint32_t pio_pad = 0x41, usb_pad;
static unsigned i2c_probe;
void nespad_read() { ++pad_poll; nespad_state = pio_pad; }
extern "C" bool ch_i2c_joy_begin(unsigned sda, unsigned scl) { assert(sda == 20 && scl == 21); ++i2c_probe; return false; }
extern "C" void ch_i2c_joy_read(uint32_t *, uint32_t *) { assert(false); }
extern "C" void ch_i2c_joy_reclock(void) { assert(false); }
uint32_t ch_usb_gamepad_state(void) { return usb_pad; }
void nespad_reclock(uint32_t khz) { assert(khz == 252000); ++pad_reclock; }
extern "C" void keyboard_init() { ++kb_init; }
extern "C" void keyboard_task() { ++kb_poll; }
extern "C" void keyboard_prepare() { ++kb_prepare; }
extern "C" void keyboard_reclock() { ++kb_reclock; }
extern "C" void sdcard_reclock() { ++sd_reclock; }
extern "C" void ui_input_enable_multicore() { ++input_multicore; }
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
int main(int argc, char **) {
    if (argc > 1) {
        ch_services_input_use_core1();
        ch_services_input_init();
#ifdef HID
        assert(kb_prepare == 1 && kb_init == 0 && input_multicore == 1);
#else
        assert(kb_prepare == 0 && kb_init == 1 && !input_multicore);
#endif
        ch_services_keyboard_poll(); ch_services_gamepad_poll();
        assert(!kb_poll && !pad_poll);
        core = 1;
        ch_services_keyboard_poll(); ch_services_gamepad_poll();
#ifdef HID
        assert(kb_poll == 1);
#else
        assert(!kb_poll);
#endif
        assert(pad_poll == 1);
        ch_services_reclock();
        assert(pad_reclock == 1 && sd_reclock == 0);
#ifdef HID
        assert(kb_reclock == 1);
#else
        assert(kb_reclock == 0);
#endif
        assert(ch_services_sd_mount());
        ch_services_reclock();
        assert(pad_reclock == 2 && sd_reclock == 1);
        puts("resident_services_test: core1 OK");
        return 0;
    }
    ch_services_gamepad_poll(); assert(pad_poll == 0);
    ch_services_input_init(); ch_services_input_init(); assert(kb_init == 1 && pad_init == 1);
    ch_services_keyboard_poll();
#ifdef HID
    assert(kb_poll == 1);
#else
    assert(kb_poll == 0);
#endif
    assert(i2c_probe == 1);
    ch_services_gamepad_poll(); assert(pad_poll == 1 && nespad_state == 0x41);
#ifdef HID
    usb_pad = 0x4000; ch_services_gamepad_poll(); assert(nespad_state == 0x4041);
    usb_pad = 0; ch_services_gamepad_poll(); assert(nespad_state == 0x41);
    pad_poll -= 2;
#endif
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
