# Classic Handhelds P2.3a: resident installation bundle

The emulator consumes launcher sources as a Git submodule. The low Common and
high Resident are separate link products of the **same** configured build. No
prebuilt UF2/BIN or independently maintained firmware blob is a dependency.
This stage is build-time packaging only: it does not write flash, install a
reset hook, activate the high runtime, or decide standalone/MOS/Kickstarter.

## Parent integration contract (RP2350 ARM secure)

After the parent's `pico_sdk_init()` and target creation:

```cmake
add_subdirectory(launcher EXCLUDE_FROM_ALL)
ch_launcher_add_common(gb_common PROFILE m2p2 HID ON)
target_link_libraries(gameboy PRIVATE gb_common)
ch_launcher_add_resident(gb_resident PROFILE m2p2 VIDEO HDMI HID ON FLASH_KIB 4096)
ch_launcher_embed_resident(gameboy gb_resident)
# The parent's selected linker script must include the fragment below.
# Call before pico_add_extra_outputs(gameboy).
```

The example names and options are illustrative; the eventual integration
passes the emulator's resolved hardware profile and video/HID options to both
builders. The parent must remove its duplicate IO implementations as described
in the Common contract. `ch_launcher_embed_resident()` runs in the directory
where the parent executable was created, with ASM enabled, for single-config
builds. The resident builder covers RP2350 ARM secure (P2 profiles) and RP2040
(P1 profiles m1p1, m2p1, PCp1). Python 3 is used at build time. No separate
command to compile the resident is needed.

### RP2040 (P1)

The bundle's boot template is the resident's initial MSP, `ch_p1_reset`
(0x10FC0201) and its complete 256-byte BOOT2, which vectors to 0x10FC0100 /
0x10FC0201. A direct boot is positively identified without a ROM boot record:
sector zero holds the application's own SDK BOOT2 (CRC valid, vectoring to
0x10000100 and to no other XIP address), its vector table at 0x10000100 and its
ABI page (`ch_direct_boot_matches_p1()`). Activation stages the high image as
on RP2350, archives the original sector zero with MAGIC 2 at 0x10FBF000 and
then replaces only the BOOT2 of sector zero; the application's vector table at
0x100 stays in place. The next watchdog boot takes the ordinary early handoff of
`resident_p1_reset.S` (mailbox 0x2003FFF8) and the application receives
`OWNER_READY`. A sector-zero failure goes to the ROM USB boot.

In the application linker script, inside `SECTIONS`, after *all* initialized
RAM/scratch load images and before the SDK `.flash_end` output section, add:

```ld
INCLUDE ch_resident_bundle.ld
```

The fragment uses the existing `FLASH` MEMORY region, does not replace the
parent linker script, keeps the input section with `KEEP`, and defines
`__ch_resident_bundle_start__` / `__ch_resident_bundle_end__`. Both are 4 KiB
aligned. The app may later reuse precisely this half-open interval, only when
installation (standalone) or the decision not to install (MOS/Kickstarter) has
been completed. In particular, do not treat the following `.flash_end` SDK
metadata as part of the reclaimable interval. The app must also protect the
rest of its live flash, the actual filesystem/ROM allocation policy, and the
active external OS if present. Applications using signed/hashed flash images
require a separate design: erasing a covered range invalidates its digest.

The CMake function compiles Resident first, extracts the ELF's allocated
file-backed sections at their PT_LOAD physical load addresses (including SRAM
initializers), then generates a temporary assembler source and `.bundle` file
in the build tree. That source contributes one low-address flash section to the
application. The post-link check rejects a missing explicit fragment, wrong
alignment, changed payload, overlap with permanent load data, or a load range
outside the configured low physical flash budget (`FLASH_KIB * 1024 - 260 KiB`).
That configured size is not a substitute for runtime JEDEC detection. If the
actual chip is smaller, a future installer must fail closed before writing.

## Bundle v1 format

All header words are little-endian, CRC is standard reflected CRC-32 (same as
Python `zlib.crc32`). There are sixteen 32-bit words, followed by the exact high
image, 0xff padding to a four-byte boundary, the launcher's original `.xip_hdr`
boot template, and 0xff padding to a sector boundary.

| Word | Field |
| --- | --- |
| 0–3 | `CHBI`, version 1, header size 64, total sector-aligned size |
| 4–6 | high destination 0x10FC0000, high image size, high image CRC |
| 7–9 | boot-template offset, boot-template size, boot-template CRC |
| 10–13 | board profile ID, video ID, HID flag, configured physical Flash KiB |
| 14–15 | activation tag (0 = stage only; 1 = INSTALLABLE), CRC of first 60 header bytes |

The default bundle is still stage-only. P2.3c.4 introduces the explicit
`INSTALLABLE` resident option and tag 1; see
[classic-handhelds-resident-activate.md](classic-handhelds-resident-activate.md).
Older readers that required reserved word 14 to be zero will reject this new
variant, rather than interpreting it as a stage-only image.

The high image includes the resident descriptors, code, constants and load
images of initialized SRAM/Scratch. Gaps are 0xff. It does not include the
application-specific ZERO_BLOCK (`.erase`) or any direct high-address UF2
blocks. The original boot template is **not** an instruction to overwrite the
app's first sector; it provides the resident vector information for later boot
integration. The installer must choose the boot mechanism, preserve the app
header and validate IRQ/VTOR ownership separately.

`src/resident_bundle.h` provides an allocation-free parser with bounded length
checks and CRC validation. It does not imply permission to install. In the
next stage, the standalone owner check, runtime physical geometry, flash
write/execution safety, actual reset/IRQ handling, and an installation state
machine must be implemented. The resident service table remains LOCAL_CRT_ONLY.
PSRAM is not used for packaging or parsing.

Tests: `python tests/resident_bundle_test.py` uses Clang/LLD, CMake/Ninja and a
host C compiler to build synthetic ARM ELFs, check the C/Python wire format,
reject corruption and bad placement, and verify automatic rebuild dependencies.
It is not a full Pico SDK compile or hardware test.
