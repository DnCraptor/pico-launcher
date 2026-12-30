# Classic Handhelds P2.3b: deferred installation, staging phase

The low embedded bundle is compiled from the launcher submodule in the same
CMake build (P2.3a). This phase provides an explicit, opt-in installation API;
no constructor or existing launcher boot path calls it. The app integrations are separate. For the subsequent explicit P2.3c.4
activation API, see [classic-handhelds-resident-activate.md](classic-handhelds-resident-activate.md).

## Ownership and result

The app startup integration must positively determine its active execution
mode and pass `ch_install_owner_t`. High flash magic alone is not proof of
ownership. `UNKNOWN` is denied, without reads or writes. For MOS/Kickstarter
there is no JEDEC probe, high flash read or write, and Common remains in the
app's low image. The precise mode-detection code awaits integration with
those boot environments. Never unconditionally select DIRECT.

| Owner | Action | Bundle reclaimable? |
| --- | --- | --- |
| Unknown | Deny | No |
| MOS / Kickstarter | Leave high flash untouched | Yes |
| Existing active Resident | Validate current reset and archived original app | Yes on success |
| Direct standalone | Identify the high flash, validate and stage high image | **No**, until boot activation |

## What is already in the high flash

A direct boot says who runs now, not whose data lies in the top 260 KiB.
`resident_high.h` identifies it, read-only (`ch_high_identify_flash()`), and
`ch_install_stage()` / `ch_install_activate()` obey it before the first erase:

| Kind | Signature | Direct installation |
| --- | --- | --- |
| `CH_HIGH_EMPTY` | all erased (a ZERO_BLOCK with an archive marker is a leftover) | allowed |
| `CH_HIGH_LAUNCHER` | Resident ABI descriptor at 0x10FC0000 | only its differing sectors are written |
| `CH_HIGH_MOS` | API table of Murmulator OS / MOS2 at 0x10FFF000 (32 Thumb pointers), also under a Resident ABI descriptor with the signature `MOSL` at +0xC0 (Murmulator OS 0.3.7+ as a boot owner) | `CH_INSTALL_OCCUPIED`, always |
| `CH_HIGH_UNKNOWN` | anything else | `CH_INSTALL_OCCUPIED`, unless `overwrite_unknown` (the user agreed) |

For the active-resident branch, verify the P2 boot descriptor and the current
reset vector, plus the normal ZERO_BLOCK marker and original reset vector of
this application. No read of the embedded bundle, which may already have been
replaced by a cartridge. No resident update. Legacy archive marker/relocated
application boot is intentionally not accepted by this RP2350 normal-image
installer. External mode relies on the caller's positive ownership decision;
no high flash signature can authorize overwriting an active external OS.

## Hardware entry point

A bundled application includes `resident_install_hw.h` and calls:

```c
ch_install_result_t result = ch_resident_stage_embedded(
    confirmed_owner, original_app_reset_thumb,
    resolved_profile, resolved_video, resolved_hid_flags);
```

The values are supplied by the future app integration (not inferred from the
bundle). Run on core0 before core1, video/audio DMA, USB, SD, PSRAM and other
XIP clients start, in the application's own initialized CRT. No asynchronous
flash clients may exist. The wrapper disables IRQs and uses SDK flash
routines which restore XIP before returning. It probes actual JEDEC capacity
via the common service and rejects an actual capacity exceeding the SDK
compile-time flash size for direct installation (SDK 2.2.0 hard-asserts that
write offsets fit). A future target configuration must allow the required
physical offsets. No change to the application linker script beyond P2.3a.

The installer validates the low bundle alignment and complete application
load end (including `.flash_end` metadata) against the actual chip's reserved
region, before accessing the high image. The configured bundle capacity must
not exceed the physical chip capacity. CRC and hardware profile/video/HID
are checked. The original low reset vector must match the expected application
reset. The portable I/O interface is in `resident_install.h`.

| Physical capacity | Archive offset (unchanged) | Resident physical offset |
| --- | ---: | ---: |
| 1 MiB | 0x0BF000 | 0x0C0000 |
| 2 MiB | 0x1BF000 | 0x1C0000 |
| 4 MiB | 0x3BF000 | 0x3C0000 |
| 8 MiB | 0x7BF000 | 0x7C0000 |
| 16 MiB | 0xFBF000 | 0xFC0000 |

The logical high address stays 0x10FC0000. Check the actual mapped physical
and logical high sector contents before any erase, use canonical physical
write offsets, skip already matching sectors, and verify both aliases after
programming each changed sector and again at completion. Program from a
256-byte word-aligned stack buffer, never from an XIP pointer. The bundle's
last partial sector is padded with 0xff. Sectors beyond the staged span are
not erased. No allocation, no PSRAM use. A failed readback stops the operation.
A later direct boot can repeat staging without rewriting identical sectors.

## Boot activation boundary

`STAGED` is **not** installed/bootable, and does not authorize reclaiming the
low bundle. Neither the first application sector nor ZERO_BLOCK is modified.
The high image and boot template are not executed by this patch. The existing
P2 reset hook changes the reset entry while leaving the application vectors
in the first sector; blindly copying the bundled boot template or entering
Resident from a live Common CRT would be incorrect. The separate P2.3c.4 activation API establishes the resident vector table,
MSP, reset/IRQ ownership, archive and transition/recovery contract before
permitting reclamation after a subsequent verified boot. Staging itself
still protects the existing boot path and performs no activation. No
automatic installation is enabled.

Use `ch_install_can_reclaim()` only on a result for the current boot, and only
reuse the precise linker bundle range, after applying the emulator's own ROM
placement and external OS constraints. The application owns cartridge storage.

## Tests

```
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -I src tests/resident_install_test.c -o install_test
./install_test
cc -std=c11 -Wall -Wextra -Werror -I tests/installer_stubs -I src -c tests/resident_install_hw_compile.c
c++ -x c++ -std=c++17 -Wall -Wextra -Werror -I tests/installer_stubs -I src -c tests/resident_install_hw_compile.c
```

The flash mock models modulo aliasing, partial erase/program failures,
readback corruption, all five supported physical capacities, and verifies
that the low image/boot sector/archived sector stay unchanged. The hardware
header compile test uses SDK-shaped stubs, not a Pico SDK cross-build.
