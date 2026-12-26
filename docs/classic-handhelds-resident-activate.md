# P2.3c.4: explicit Resident boot activation (RP2350 ARM secure)

This is a separate, opt-in application operation. It does not enable an
installer from either a constructor or the standalone launcher's main().
The current HIGHVEC/RESETSTUB/PRECRT/PREMENU standalone defaults are unchanged.
No application (emulator, MOS or Kickstarter) is integrated by this patch.

## Bundle / build contract

Use the existing parent builders, but explicitly select the activation variant:

```cmake
ch_launcher_add_resident(gb_resident PROFILE m2p2 VIDEO HDMI HID ON
                         FLASH_KIB 4096 INSTALLABLE)
ch_launcher_embed_resident(gameboy gb_resident)
```

INSTALLABLE selects HIGH_VECTORS, RESET_STUB, PRE_CRT, PRE_CRT_MENU together
and enables a high VTOR switch in the SDK-reset fallback before the resident
CRT starts. This is needed because the installed low IRQ vectors are those
of the application. Initial MSP must match the application's initial MSP.
The early-app paths still use the archived application's MSP/reset and low
VTOR. The boot template itself is **never** written to sector zero.

The packer verifies the activation stub symbol and the high SDK/IRQ vectors.
Header word 14 is now 1 for this variant, 0 for the original stage-only
bundle; CRC includes this word. Existing stage-only bundles remain readable.
Standalone RESET_STUB experiments not built with INSTALLABLE still cannot be
embedded. The post-link check also requires the application's SDK 2.2.0
ordinary unsigned ARM secure vector boot, matching MSP, SDK IMAGE_DEF in
the first 512 bytes, and the simple linked end block beyond the bundle.
Explicit entry/VTOR, signed/hashed/load-map, TBYB and custom image formats
are not supported. Activation repeats the boot metadata, initial MSP and bundle integrity checks
against actual flash before staging; CRC is integrity, not authentication.

## Startup integration

Only call from the application's initialized CRT on core0 before core1,
DMA, video, USB, SD, PSRAM or other XIP users start. A positively established
DIRECT/RESIDENT/MOS/KICKSTARTER owner, the original application Thumb reset
address, and resolved hardware IDs must be supplied by the application.
Never infer DIRECT solely from high flash magic or a return value. There
is still no generic MOS/Kickstarter owner detector.

```c
#include "resident_activate_hw.h"
// Supply storage from an already available 4 KiB internal SRAM buffer.
// Do not allocate 4 KiB on the default SDK stack or place it in PSRAM.
ch_install_result_t result = ch_resident_activate_embedded(
    confirmed_owner, original_app_reset_thumb, profile, video, flags,
    sector_words);
if (ch_install_can_reclaim(result)) {
    // Only now may the caller reclaim its exact low bundle interval,
    // subject to its own cartridge storage/OS policy.
}
```

No permanent buffer is added to Resident or Common. The supplied buffer is
used only in the direct installation operation and must be writable,
word-aligned, exclusive internal SRAM for that entire call. A successful
direct hardware call triggers a watchdog reset and does not return.
The portable test API returns ACTIVATED instead; this is **not** reclaimable.
On the next boot the application must positively establish RESIDENT
ownership and check ACTIVE again. The active check compares the complete
low sector to the original archive except Reset and the archive marker;
the bundle is not read, as it may already hold cartridge data.
UNKNOWN is denied; MOS/Kickstarter never access high flash or JEDEC.
There is no automatic Resident update when an existing Resident owns boot.

## Installation on demand (recommended)

The bundle stays in the low image. It is copied to the high flash only when
the user starts another firmware, and gets control to flash it:

1. Browser callback for a UF2, when no Resident owns the boot: check the
   direct boot and `ch_high_identify_flash()`; refuse for `CH_HIGH_MOS`, ask
   for `CH_HIGH_UNKNOWN` (`ch_browser_confirm()`); then
   `ch_launcher_write_request()`, unmount SD,
   `ch_handoff_set(CH_HANDOFF_INSTALL or CH_HANDOFF_INSTALL_OVER, hash)` and
   the application's safe watchdog reset.
2. Early in main(), after `ch_launcher_take_owner()` and under the startup
   contract above:

```c
const ch_install_order_t order = ch_launcher_take_install();
if (order.pending) {
    result = ch_resident_activate_request(CH_INSTALL_DIRECT, reset, profile,
        video, flags, sector_words, order.overwrite_unknown, &order.hash);
    // Returned: nothing was flashed. Delete CH_HANDOFF_REQUEST_FILE, tell why.
}
```

On success it arms `CH_HANDOFF_FLASH` instead of the application restart, so
the Resident starts and flashes the chosen UF2. An ordinary boot of the
application never writes to the high flash. pico-nes uses this.

## Commit order and recovery

1. Validate ordinary direct vectors, both boot metadata blocks, installation
   tag, matching MSP, physical capacity, bundle/profile/CRC, and aliases.
2. Stage and verify the entire high image with the existing installer.
3. Archive the original first sector at canonical physical ZERO_BLOCK,
   with the established normal archive marker at its final word. Verify
   the complete sector through both aliases. An archive failure leaves
   the low boot sector unchanged; direct installation can be retried.
4. Restore the original final word in the SRAM copy and change **only**
   the reset vector at offset 4 to the bundled Resident reset stub.
   Erase/program sector zero as a single RAM-resident bridge; verify the
   full 4 KiB. SDK flash routines execute in RAM. On a failed low-sector
   readback, the bridge invokes ROM BOOTSEL recovery without returning to
   potentially damaged XIP code.
5. Cancel known stale CHL2 scratch state, clear UI magic, set the normal
   one-shot boot magic and request a normal watchdog reset. An unrelated
   scratch protocol causes denial before writing flash.

This cannot make sector-zero erase atomic across power loss. Power loss
while sector zero is being rewritten can require a USB BOOTSEL reflash.
The archive is committed first but is not a bootrom recovery partition.
No automatic inverse migration or power-fail atomicity is claimed. Keep
the original UF2 and use a test device for the first activation UAT.

## Verification

Host tests exercise 1/2/4/8/16 MiB capacities, stage interruptions, archive
and boot-sector failures, physical/logical alias mismatches, unsupported
metadata, mismatched MSP, active readback, and external/unknown ownership.
A real SDK 2.2.0 / GNU Arm 13.3.1 M2P2 HDMI/HID resident and SDK app were
cross-linked and packed (without picotool). The RAM bridge and SDK flash
function placement and high-vector fallback were inspected in the ELF.
The standalone M2P2 HDMI/HID low boot and complete high load image were
byte-for-byte identical to the baseline 65544edb build with the same SDK,
toolchain and configuration.
The real linked app bytes also passed the portable activation and subsequent
ACTIVE check with a reclaimed bundle, using a 4 MiB host flash model.
Physical activation/boot recovery requires hardware UAT with the first
integrated application; a working standalone launcher alone does not prove
the new activation path.

## Direct RP2350 application integration

For a normal low-linked SDK application, use
`ch_launcher_add_application_abi(app EMBED_RESIDENT)` followed by the
existing INSTALLABLE resident and `ch_launcher_embed_resident` builders.
The latter supplies the exact packed profile/video/HID IDs and raises the
SDK flash-write limit to 16 MiB. The actual chip capacity must still be
validated (JEDEC/aliases); do not use that compile-time limit as cartridge
capacity. The generated linker script reserves the bundle before the SDK
end block, with no high flash blocks in the application's UF2.

Game Boy uses this on regular P2 builds. It captures ROM boot info before
SDK bootrom reset, consumes a valid Resident owner first, and otherwise
checks the original ROM route, the low vector table and its own ABI
menu entry with `ch_direct_boot_matches`. Only a normal direct or
base-address flash-update boot is authorized; chained, relocated,
partitioned, unknown, or pending TBYB boots are rejected. It invokes the
existing activation bridge on core0 before the extra core, PSRAM and
peripherals. Existing Resident ownership does not trigger an update.

The first successful activation resets automatically. Retain the full
bundle for now: do not put a cartridge across the SDK end metadata
or reclaim sectors before proving subsequent ownership. RP2040 and the
legacy relocated build continue using the existing owner handoff without
embedded activation.
