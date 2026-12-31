# Classic Handhelds resident launcher: P1

Scope: pico-launcher, pico-gameboy, pico-wonderswan, pico-gamate, pico-watara.
No SDK integration. The existing resident flash layout and boot protocol remain
unchanged. P1 is implemented for the current RP2350 ARM launcher.

## Image contract

* XIP loader region: `0x10FC0000..0x10FFFFFF` (256 KiB).
* Archived application header (ZERO_BLOCK): `0x10FBF000..0x10FBFFFF` (4 KiB).
* Physical flash is discovered from the JEDEC ID. These logical addresses alias
  the last 260 KiB on supported power-of-two devices. Ordinary UF2 blocks must
  remain below `physical_size - 260 KiB`; no lower alias may be programmed.
* The flasher accepts one SDK-style, ascending, 256-byte-page RP2350 ARM
  image, with the separate picotool absolute workaround block ignored. The
  board-suffix legacy format retains its 64 KiB image base. Family-less UF2
  is accepted for legacy compatibility. Sparse pages in touched sectors are
  filled with 0xFF. UF2 metadata, vectors, bounds and completeness are checked
  before any erase. Unknown JEDEC densities and conflicting images are rejected.
* Pages in the logical upper 260 KiB are skipped only when the incoming
  application has an explicit `CH_LAUNCHER_CAP_BUNDLED_HIGH` descriptor.
  Otherwise reject the entire image before erasing anything: MOS or another
  high-flash application must not be silently installed without its upper code.
  The original ZERO_BLOCK archival operation is the only deliberate write to
  the reserved area. The only exception is a whole standalone launcher (v5):
  see "Replacing the launcher".
* Standalone application packages for deferred installation should embed the
  resident image as ordinary low-flash data rather than emitting high pages.
  They do not need the BUNDLED_HIGH flag.

## Replacing the launcher (v5)

`launcher_update()` in `src/main.cpp`, checks in `src/launcher_update.h`. A
`.uf2` with pages only in the first sector and in the upper 260 KiB is a
launcher, not an application. It is collected in SRAM (~110 KB) and accepted
with the ABI 2 descriptor, a complete runtime manifest of this chip and its own
start (RP2040: BOOT2 to `0x10FC0100` / `0x10FC0201`; RP2350: the reset vector).
`CH-LAUNCHER-BOARD:<profile>` in the image must not name another board; v4 has
no such mark. The descriptor of Murmulator OS (`MOSL`) is refused.

After the user's consent, only code in RAM runs, core 1 stopped:

1. the first sector of the installed application with its own start, from
   ZERO_BLOCK, if that archive belongs to it: it boots alone from now on;
2. the new launcher at the top of the flash, each sector verified;
3. the first sector with the start of the new launcher, then a reset into its
   browser. ZERO_BLOCK is not changed.

A sector that cannot be written after three attempts ends in BOOTSEL.

```
c++ -std=c++17 -Wall -Wextra -Werror tests/launcher_update_test.cpp -o /tmp/launcher_update_test
/tmp/launcher_update_test [launcher.uf2 ...]
```

## Provisional application descriptor (ABI 1)

See `src/launcher_abi.h`. Little-endian 32-bit fields. The descriptor lives
at application base + 0xF00 (`0x10000F00` for the normal image,
`0x10010F00` for the old 64 KiB image). The integration linker script must
reserve this page and verify that boot metadata fits before it; the final
word of the sector remains reserved for the old ZERO_BLOCK marker.

`CAP_MENU`, menu entry and associations are reserved for the next iteration.
They describe application-context data, not callable launcher-context functions.
The resident code must never call application functions before application
startup. P1 uses the descriptor only for the high-block policy. Boot/menu
handoff, an explicit UF2 request protocol and association layout will be tested
with pico-gameboy before porting them to the other three emulators.

## Deferred installation (not implemented in P1)

Install the original linked resident image only after standalone boot has
been positively identified. Never replace the high region while running
under MOS or Kickstarter. Distinguish execution mode from stale signatures
in flash. Preserve the existing archived application boot/vector protocol.
RP2040: see "RP2040 (P1)" in classic-handhelds-resident-bundle.md.

## Tests

Host policy test:

```
c++ -std=c++17 -Wall -Wextra -Werror tests/uf2_policy_test.cpp -o /tmp/uf2_policy_test
/tmp/uf2_policy_test
```

On hardware, first test existing ordinary UF2 switching with a known-good
USB recovery image available. P1 does not claim atomicity across power loss.
