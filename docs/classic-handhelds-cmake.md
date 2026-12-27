# Launcher source integration (P2.2d)

The launcher can still be configured and built as a standalone project with
its existing options, output names and output directory. Its CMake entry point
now uses the same source-target builder that a parent emulator will use.

In a parent project, initialize Pico SDK once for the selected board, then
register the launcher functions (for example, after adding this repository as
`launcher/` Git submodule):

```cmake
add_subdirectory(launcher EXCLUDE_FROM_ALL)
ch_launcher_add_resident(my_resident
    PROFILE m2p2 VIDEO HDMI HID ON FLASH_KIB 4096)
```

Alternatively include `launcher/cmake/LauncherTargets.cmake` directly. These
are alternative registration mechanisms, not two required steps. Registering
functions does not create targets, change parent options/output directories,
or import or initialize Pico SDK. Call `ch_launcher_add_resident` after
registration and SDK initialization. Its arguments must be derived from the
parent's resolved hardware configuration, not independent cache options.

* PROFILE: `m1p2`, `m2p2`, `z0p2`, `PCp2`, `PC3p2` (existing launcher wiring profiles;
  `pico2` alone cannot distinguish M1 and M2).
* VIDEO: `HDMI`, `VGA`, `TV`, `TV-SOFT`, `TFT-ST7789`, `TFT-ILI9341`,
  `VGA-HDMI` (both drivers, the output is found at power-on; standalone:
  `-DVGA_HDMI=ON`). PCp2 and PC3p2 accept HDMI only, z0p2 has no VGA. The caller resolves the video selection once.
* HID: explicit ON/OFF. FLASH_KIB: positive integer, defaults to 4096.
  The actual flash capacity is still detected at runtime. The resident uses
  the existing logical 16 MiB XIP layout.

The new target is a separate high-linked ELF with its own CRT, using only
launcher sources and the parent's selected SDK/toolchain. Its generated PIO
headers and linker script live under `ch_launcher/<target>/` in the caller's
binary directory. The target does not link the parent's generic `fatfs`,
`sdcard`, `graphics`, etc. targets. `pico_add_extra_outputs(my_resident)` is
optional if a standalone UF2 is desired, and is called automatically for the
standalone launcher build.

P2.2d does **not** introduce the Common library, package the resident into
an emulator, enable cross-CRT calls or add RP2040 support. No target firmware
or its existing hardware profile is changed. Parent board headers/global
compiler definitions must be compatible with the selected launcher profile;
reconciliation of their pin and resource mappings is part of integration.
