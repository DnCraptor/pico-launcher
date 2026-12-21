#include "resident_services.h"
#include <pico.h>
#include <hardware/clocks.h>
#include <hardware/flash.h>
#include "nespad.h"
/* The murmulator I2C joysticks share the NES pad connector: SDA on CLK,
   SCL on LATCH, where those pins are an I2C pair (not on PICO_PC). */
#if !defined(CH_NO_I2C_JOY) && (NES_GPIO_CLK % 2 == 0) && (NES_GPIO_LAT == NES_GPIO_CLK + 1)
#define CH_I2C_JOY 1
#include "i2c_joy.h"
#endif
#ifdef HID
#include "usb_gamepad.h"
#endif
#include "ff.h"
#include "sdcard.h"
#include "uf2_policy.h"
#ifndef CH_LAUNCHER_COMMON
#include "launcher_handoff_hw.h"
#endif
extern "C" {
#include "ps2.h"
#include "ui/ui_input.h"
}

namespace ch_services { volatile uint32_t input; }
using ch_services::input;

static FATFS volume;
static bool mounted;
static bool input_initialized;
static bool gamepad_ready;
#ifdef CH_I2C_JOY
static bool i2c_joy_ready;
#endif
static uint32_t pad1_state, pad2_state; /* without the USB pads */
static uint8_t gamepad_core;
#ifdef HID
static uint8_t keyboard_core;
#endif

void ch_services_input_init(void) {
    if (input_initialized) return;
#ifdef HID
    if (keyboard_core) keyboard_prepare();
    else keyboard_init();
#else
    keyboard_init();
#endif
#ifdef CH_I2C_JOY
    i2c_joy_ready = ch_i2c_joy_begin(NES_GPIO_CLK, NES_GPIO_LAT);
    if (!i2c_joy_ready)
#endif
    gamepad_ready = nespad_begin(clock_get_hz(clk_sys) / 1000,
                                 NES_GPIO_CLK, NES_GPIO_DATA, NES_GPIO_LAT);
    input_initialized = true;
}

void ch_services_keyboard_poll(void) {
#ifdef HID
    if (input_initialized && get_core_num() == keyboard_core) keyboard_task();
#endif
}

/* NES/SNES pads or an I2C joystick, and with HID the USB pads
   (usb_gamepad.cpp) as one more SNES pad on port 1 */
void ch_services_gamepad_poll(void) {
    if (get_core_num() != gamepad_core) return;
    if (gamepad_ready) {
        /* nespad_read() keeps the state while the PIO is still shifting:
           give it back the state without the USB pads. */
        nespad_state = pad1_state;
        nespad_state2 = pad2_state;
        nespad_read();
        pad1_state = nespad_state;
        pad2_state = nespad_state2;
    }
#ifdef CH_I2C_JOY
    else if (i2c_joy_ready) {
        ch_i2c_joy_read(&pad1_state, &pad2_state);
    }
#endif
    nespad_state = pad1_state;
    nespad_state2 = pad2_state;
#ifdef HID
    nespad_state |= ch_usb_gamepad_state();
#endif
}

void ch_services_gamepad_use_core1(void) {
    gamepad_core = 1;
}

void ch_services_input_use_core1(void) {
    if (input_initialized) return;
    gamepad_core = 1;
#ifdef HID
    keyboard_core = 1;
    ui_input_enable_multicore();
#endif
}

void ch_services_reclock(void) {
    if (gamepad_ready) nespad_reclock(clock_get_hz(clk_sys) / 1000);
#ifdef CH_I2C_JOY
    if (i2c_joy_ready) ch_i2c_joy_reclock();
#endif
#ifdef HID
    if (input_initialized) keyboard_reclock();
#endif
    if (mounted) sdcard_reclock();
}

bool ch_services_sd_mount(void) {
    if (mounted) return true;
    if (f_mount(&volume, "SD", 1) == FR_OK) {
        mounted = true;
        return true;
    }
    // A failed immediate mount may still register the FATFS work area.
    f_mount(nullptr, "SD", 0);
    return false;
}

bool ch_services_sd_unmount(void) {
    if (!mounted) return true;
    if (f_mount(nullptr, "SD", 0) != FR_OK) return false;
    mounted = false;
    return true;
}

uint32_t ch_services_flash_capacity_locked(void) {
    const uint8_t tx[4] = {0x9f, 0, 0, 0};
    uint8_t rx[4] = {};
    flash_do_cmd(tx, rx, sizeof(tx));
    return uf2_policy::capacity(rx[1], rx[2], rx[3]);
}
extern "C" {
bool __time_critical_func(handleScancode)(const uint32_t ps2scancode) {
    if (!ps2scancode)
        return true;

    ui_input_handle_scancode(ps2scancode);
    if (ui_input_is_blocked()) {
        input = 0;
        return true;
    }
    // ps2kbd reports XT set-1 make/break codes. Extended keys keep the E0
    // prefix in the upper byte (E050/E0D0), while the launcher uses only the
    // normalized low-byte code (50). Keep input as the current key state:
    // set it on make and clear it only on the matching break.
    const uint8_t raw_scancode = (uint8_t)ps2scancode;
    const uint8_t scancode = raw_scancode & 0x7F;

#ifndef CH_LAUNCHER_COMMON
    // Resident owns this keyboard. Do not also handle DEL as a file action.
    const uint8_t reset_mods = UI_MOD_CTRL | UI_MOD_ALT;
    if (!(raw_scancode & 0x80u) && scancode == 0x53u &&
        (ui_input_modifiers() & reset_mods) == reset_mods) {
#if PICO_RP2040
        constexpr uintptr_t mailbox = 0x2003fff8u;
#else
        constexpr uintptr_t mailbox = 0x2007fff8u;
#endif
        ch_handoff_clear();
        volatile uint32_t *const magic = (volatile uint32_t *)mailbox;
        magic[0] = 0;           // no pending application jump
        magic[1] = 0x17f00fff; // force launcher UI on restart
        __asm volatile ("dmb" ::: "memory");
        watchdog_reboot(0, 0, 0);
        for (;;) tight_loop_contents();
    }
#endif

    // Keep the launcher's existing held-key model while the viewer/editor use
    // the event queue. Clear only the release of the currently active key.
    if (raw_scancode & 0x80) {
        if (input == scancode)
            input = 0;
    } else {
        input = scancode;
    }

    return true;
}
}
