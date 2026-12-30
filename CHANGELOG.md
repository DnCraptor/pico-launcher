# Unreleased

- Pico Computer 3 (`PC3p2`, HDMI): profile for the emulators; the SD card wiring is found at start (SPI1 before version 3.4, GP28..30 through PIO2 from it)
- The top flash is identified before the Resident is copied there: Murmulator OS / MOS2 is never overwritten, unknown data only with the user's consent (`CH_INSTALL_OCCUPIED`)
- Murmulator OS 0.3.7+ as a boot owner: its descriptor at 0x10FC0000 is not taken for a Resident, the OS is never overwritten
- Installation on demand for the emulators: the Resident stays in the low image, is copied to the top only to flash another firmware, and flashes it (`CH_HANDOFF_INSTALL`)
- VGA-HDMI Resident: both drivers, the output is found at power-on
- TV and TV-SOFT on Murmulator 2 (`m2p1`, `m2p2`): the output starts at GP12, as HDMI and VGA do there; it was at GP6, on the pins of the SD card and the sound
- `ch_browser_confirm()`: Yes / No from keyboard and gamepad

# v0.1.0

First release