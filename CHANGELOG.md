# v5

- The launcher replaces itself: a launcher `.uf2` (v4 or newer, the same chip) chosen in its browser. It asks first and warns: if the update fails, the launcher is gone, and the board is flashed only from outside, by BOOTSEL. The file is read and checked as a whole in RAM before the first write; the installed firmware stays. After a power loss that firmware starts by itself, except in the short moments when the first sector is written
- The image has the name of its board (from v5 on): a launcher for another board is refused
- Older launchers (another place in the flash) are still refused, nothing is written

# v4

- RP2040 is supported again: `m1p1`, `m2p1` and `PCp1` start ordinary `.uf2` files
- Olimex RP2040-PICO-PC (`PCp1`, `PCp2`, HDMI)
- `-HID` builds for every board: USB keyboards and USB gamepads (XInput, DualShock 4, DualSense, Logitech F710, HID joysticks)
- Murmulator I2C joysticks on the NES connector: Wii, PCF8574 / PCF8575 and MCP23017 button boards, NES and SEGA pads
- Browser: F1 help, F3 viewer, F4 editor, F8 / Del deletes files and directories; no limit of the directory size by memory
- Ctrl+Alt+Del restarts into the launcher
- The UF2 file is checked as a whole before the flash is erased; the launcher's own area is protected
- The header shows the flash and the PSRAM found
- The LED is on only while the SD card or the flash is accessed
- USB drive mode: it can be entered again after a safe eject
- For the emulators: the launcher can be embedded into a firmware (Resident), and its browser, input and SD card code linked into it (Common); a firmware with its own menu gets it on SELECT
- File names have the version; the version is in the binary information of the image
- The compiler warnings are fixed, `-w` is removed; the old release workflow is removed
- Pico Computer 3 (`PC3p2`, HDMI): profile for the emulators; the SD card wiring is found at start (SPI1 before version 3.4, GP28..30 through PIO2 from it)
- The top flash is identified before the Resident is copied there: Murmulator OS / MOS2 is never overwritten, unknown data only with the user's consent (`CH_INSTALL_OCCUPIED`)
- Murmulator OS 0.3.7+ as a boot owner: its descriptor at 0x10FC0000 is not taken for a Resident, the OS is never overwritten
- Installation on demand for the emulators: the Resident stays in the low image, is copied to the top only to flash another firmware, and flashes it (`CH_HANDOFF_INSTALL`)
- VGA-HDMI Resident: both drivers, the output is found at power-on
- TV and TV-SOFT on Murmulator 2 (`m2p1`, `m2p2`): the output starts at GP12, as HDMI and VGA do there; it was at GP6, on the pins of the SD card and the sound
- `ch_browser_confirm()`: Yes / No from keyboard and gamepad

# v3

2026-02-13

- RP2350: starts ordinary `.uf2` files, no special build of a firmware is needed
- Murmulator 2.0 (`m2p2`)
- Flash chips up to 16 MB
- Waveshare RP2350-PiZero (`z0p2`, HDMI; files added 2026-07-14)

# m1p2

2025-02-21

- Murmulator 1.x with a Pico 2

# v0.1.0

First release