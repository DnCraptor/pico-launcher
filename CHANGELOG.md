# Unreleased

- The top flash is identified before the Resident is copied there: Murmulator OS / MOS2 is never overwritten, unknown data only with the user's consent (`CH_INSTALL_OCCUPIED`)
- Installation on demand for the emulators: the Resident stays in the low image, is copied to the top only to flash another firmware, and flashes it (`CH_HANDOFF_INSTALL`)
- VGA-HDMI Resident: both drivers, the output is found at power-on
- `ch_browser_confirm()`: Yes / No from keyboard and gamepad

# v0.1.0

First release