# P2.2b — resident layout and local service table

The existing RP2350 boot descriptor (P2) remains at `0x10FC0000`, 24 bytes.
A read-only runtime manifest follows at `0x10FC0018` (108 bytes), then a
local service table at `0x10FC0084` (48 bytes on ARM). The linker asserts the
addresses, sizes and scratch/stack bounds. No arbitrary SRAM reservation is
introduced and the boot, flash policy and watchdog handoff are unchanged.

`src/resident_runtime.h` describes the little-endian 32-bit manifest. It
reports the actual linked static main SRAM span (including vector table,
initialized code/data, zero-initialized data, noinit and alignment), scratch
X/Y spans, load addresses, and standalone stack/heap boundaries. It is not
an initialization recipe. In particular TLS, SDK initialization, interrupts,
PIO/DMA claims, USB, allocator state, and global constructors still require
explicit coordination. The manifest includes fallback video state; it does
not yet measure a stripped service-only image.

The service table (`src/resident_api.h`) is exercised from the launcher after
its own CRT startup. It is **LOCAL_CRT_ONLY**, not a callable cross-image ABI.
Do not call these addresses from an independently linked emulator even if
its P2 boot descriptor matches. Do not copy `.data` over an active application.
All FatFS state remains resident-owned. The new manifest/table consume no
persistent SRAM, do not allocate PSRAM, and do not change board/video modes.

To report exact sizes from a real build:

```
python tools/resident_layout.py path/to/launcher.elf
```

The next step is a service-only link/runtime arrangement: keep common SDK
ownership singular, isolate resident mandatory state from fallback video and
use the application's allocator or explicit borrowed SRAM for transient UI.
A low-linked copy for MOS/Kickstarter will use the same service implementation,
not the high-image addresses. Cartridge placement remains emulator-owned;
PSRAM initialization and block services are not implemented by this patch.

Host tests:

```
c++ -std=c++17 -Wall -Wextra -Werror tests/resident_runtime_test.cpp -o /tmp/ch-layout
/tmp/ch-layout
c++ -std=c++17 -Wall -Wextra -Werror src/resident_api.cpp tests/resident_api_test.cpp -o /tmp/ch-api
/tmp/ch-api
```
