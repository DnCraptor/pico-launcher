#pragma once
/* USB gamepads of Common: XInput (Xbox 360 / One / OG and compatibles),
 * Sony DualShock 4 / DualSense, Logitech F710 (D-mode), a few clone pads and
 * any HID joystick / gamepad decoded by its report descriptor.
 *
 * Every pad is reduced to the (S)NES bits of nespad.h, by position:
 *   south (Xbox A, Cross, SNES B)     -> DPAD_A
 *   west  (Xbox X, Square, SNES Y)    -> DPAD_B
 *   east  (Xbox B, Circle, SNES A)    -> DPAD_Y
 *   north (Xbox Y, Triangle, SNES X)  -> DPAD_X
 *   LB / L1 -> DPAD_LT, RB / R1 -> DPAD_RT, Start / Options -> DPAD_START,
 *   Back / Share / Create / Select -> DPAD_SELECT,
 *   D-pad, hat and the left stick -> the directions.
 * ch_services_gamepad_poll() ORs them into nespad_state, so an application
 * sees a USB pad as an SNES pad on port 1.
 * Decoders ported from pico-speccy (src/drivers/usbhost). */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All attached USB pads together, DPAD_* bits (0 without any). */
uint32_t ch_usb_gamepad_state(void);

/* hid_app.cpp: a HID interface in slot `slot` (0..CFG_TUH_HID-1) */
void ch_usb_gamepad_mount(unsigned slot, uint8_t dev_addr, uint8_t instance, uint8_t itf_protocol,
                          const uint8_t *desc, uint16_t desc_len);
void ch_usb_gamepad_umount(unsigned slot);
/* true: the report was a gamepad's (vendor-known or decoded by its descriptor) */
bool ch_usb_gamepad_vendor_report(unsigned slot, const uint8_t *report, uint16_t len);
/* a Desktop Joystick / Gamepad report; report[0] is the report id if has_id */
bool ch_usb_gamepad_generic_report(unsigned slot, const uint8_t *report, uint16_t len, bool has_id);
/* a report of an interface TinyUSB could not parse: by the pad's own descriptor only */
bool ch_usb_gamepad_layout_report(unsigned slot, const uint8_t *report, uint16_t len);
/* 0810:0001 announces boot keyboard/mouse but sends joystick reports */
bool ch_usb_gamepad_boot_impostor(unsigned slot);

#ifdef __cplusplus
}
#endif
