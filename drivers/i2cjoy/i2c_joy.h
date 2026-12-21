#pragma once
/* Murmulator I2C joysticks (the "joysticks" library of the murmulator
 * projects), on the NES pad connector: SDA on the NES CLK pin, SCL on the
 * NES LATCH pin.
 *   0x52  Wii Nunchuk / Classic Controller (and clones), 100 kHz
 *   0x20  PCF8575, 16 buttons (P0 = the Dendy byte)
 *   0x21  PCF8575, two NES/SNES pads
 *   0x22  PCF8575, two SEGA pads
 *   0x23  MCP23017, 16 buttons
 *   0x24  MCP23017, two NES/SNES pads
 *   0x25  MCP23017, two SEGA pads
 *   0x26  PCF8574, 8 buttons (the Dendy byte)
 * The bus is probed once at start; without an answer the pins stay free for
 * the GPIO NES pad. Pads are reported as DPAD_* bits of nespad.h. */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Probes the bus; true when a joystick answered (the pins are then I2C). */
bool ch_i2c_joy_begin(unsigned sda_pin, unsigned scl_pin);
/* Reads the pads (at most every few ms; otherwise the last state). */
void ch_i2c_joy_read(uint32_t *pad1, uint32_t *pad2);
/* After a clk_peri change */
void ch_i2c_joy_reclock(void);

#ifdef __cplusplus
}
#endif
