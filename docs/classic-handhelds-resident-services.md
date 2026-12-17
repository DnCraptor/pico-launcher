# Classic Handhelds P2.2a: service ownership

This is an internal separation inside the existing RP2350 launcher, not a
cross-image ABI. No emulator or SDK changes. Existing P1/P2 boot and UF2
protocols remain unchanged.

* The resident service module owns the single FATFS volume and input startup.
  Core0 is the sole FatFS and USB keyboard polling owner. The gamepad polling
  owner is core0 before video startup and core1 afterward. The standalone
  browser and viewer/editor use these same services. USB MSC takes exclusive
  possession of SD after unmount and returns it after safe eject/remount.
* UF2 sector scratch (4096 bytes) is allocated only while flashing, before
  core lockout/IRQ disable. Allocation failure occurs before erase. This uses
  the existing launcher's allocator, not PSRAM. The buffer is freed on return;
  successful firmware installation resets the chip.
* Standalone RP2350 Resident probes PSRAM on CS1 before input/video/core1
  startup, using the actual chip package and selected board profile. The
  read-ID check runs from SRAM with IRQs disabled and restores QMI direct
  mode and GPIO configuration. It leaves the chip in SPI mode; the next
  guest initializes its own QPI/mapped interface. It does not write PSRAM,
  test its capacity or introduce a PSRAM allocator. RP2040 skips this probe.
  Its contents and cartridge placement decisions belong to the emulator.
* The UI status badge is bracketed: [FLASH], [PSRAM], [FLASH/PSRAM].

## Subsequent runtime/linker work

The module still uses normal SDK/FatFS/USB/PIO state in the launcher's own
.data/.bss. An independently linked emulator cannot call these functions yet.
Before exporting them as a fixed-address table, establish the resident RAM
layout and initialization of its data, IRQs and SDK dependencies, explicitly
coordinate the app heap/stack and driver resources, and support a low-linked
copy for MOS/Kickstarter. Do not run the resident CRT over an active emulator.
No automatic high-flash installation is added by this change.

## Host tests (hardware mocked)

```
c++ -std=c++17 -Wall -Wextra -Werror -DCH_LAUNCHER_COMMON=1 -DHID=1 \
    -Itests/resident_services_stubs src/resident_services.cpp \
    tests/resident_services_test.cpp -o /tmp/ch-services
/tmp/ch-services
```

Repeat without `-DHID=1` for the PS/2 IRQ configuration. Hardware and
cross-image runtime tests remain necessary.

## Common linked into an emulator

A HID Common consumer with input on core1 must install its optional raw report
observer through `ch_keyboard_set_report_hook` (see `resident_keyboard.h`),
call `ch_services_input_use_core1()` and `ch_services_input_init()` on core0,
then poll `ch_services_keyboard_poll()` and `ch_services_gamepad_poll()` on
core1. PS/2 PIO is configured on core0 before core1 starts; the USB host is
started by the first keyboard poll on its owning core. The observer receives
merged PS/2 and USB reports, including disconnect releases, in addition to the
Common UI key events. The UI queue uses a hardware spinlock in this mode.
The standalone Resident retains its original core0 keyboard ownership.

Mount SD with `ch_services_sd_mount()` on core0; link no second FATFS, keyboard,
USB host, gamepad or SD driver. After changing the system clock, call
`ch_services_reclock()` with the polling core paused and no SD transfer active.
The caller owns the renderer and emulator-specific controls. This is ordinary
static Common linkage, not activation of a separately linked Resident image.
