# P2.2e: Common source library (same CRT)

The source submodule now provides two CMake entry points after the parent
initializes Pico SDK:

```cmake
add_subdirectory(launcher EXCLUDE_FROM_ALL)
ch_launcher_add_common(gb_common PROFILE m2p2 HID ON)
target_link_libraries(gameboy PRIVATE gb_common)
```

The profile and HID values are to be derived from the parent configuration in
the eventual emulator integration. This is an INTERFACE source library, not a
prebuilt archive or a second CRT. Its sources are compiled in the consuming
executable. It owns FATFS, SD, keyboard, gamepads, and USB host/device support.
Do not also link the emulator's copies of these drivers or TinyUSB callbacks;
their include paths/configuration must be reconciled in the integration. The
same source list for I/O is used by the Resident target. No fallback video
sources, hardware video pin definitions, Flash size override, independent
linker script, or resident service table are attached by Common. Application
video and audio remain application-owned.

Common uses the shared browser implementation in `src/main.cpp` with
`CH_LAUNCHER_COMMON` excluding the resident writer, startup constructor and
`main()`. This is a transitional source split; it does not enable calling an
independently linked high-address image. Neither automatic resident packaging
nor the low-to-high installation is implemented by this change.

The local API is in `src/browser_api.h`. Initialize the launcher input service
once on core0, before allocating conflicting PIO resources. Enter the
application's text mode and bind its `ui_video_backend_t` using `ui_video_bind`.
Report ready memory services and optional footer items with the existing UI
API. Call `ch_browser_run` on core0 with no application files open. The
browser uses the one FATFS volume and leaves it mounted on return. The caller
owns the video mode and may unbind and restore it after return. No PSRAM is
used by the browser. With no valid text backend, Common returns an error
without drawing or mounting SD.

The callbacks distinguish ROM/file actions from the built-in firmware
association. Classification takes a filename and must not perform I/O during
a FATFS directory scan. A true action result closes the browser; a false
result reopens the same directory, and the callback must leave its text
backend usable. The catalog window and workspace are freed before executing
an action. The callback's path is borrowed. The optional Help callback returns
borrowed text lines; absent or empty Help falls back to launcher defaults.
The old standalone UF2 writer is still used by the resident wrapper. Common
only dispatches firmware files to the caller-provided handler; it must never
write a resident image over MOS/Kickstarter or a running low-address image.
No cross-image function pointers, PSRAM allocator, or changes to the P2 boot
protocol are introduced.

Common accepts RP2040 (`m1p1`, `m2p1`, `PCp1`) and RP2350 ARM
(`m1p2`, `m2p2`, `z0p2`, `PCp2`). The P1 I/O maps match the
corresponding P2 maps; the file association keeps the actual profile name.
RP2040 Common does not include the RP2350 Resident boot or installation
code. RP2040 Resident, its installer and UF2 writer are separate work.

Host tests (from repository root):

```sh
python tests/cmake_targets_test.py
cc -std=c11 -Wall -Wextra -Werror -fsanitize=undefined \
  -DCH_LAUNCHER_COMMON=1 -c src/ui/ui_video.c -o /tmp/ui_video_common.o
c++ -std=c++17 -Wall -Wextra -Werror -fsanitize=undefined \
  -DCH_LAUNCHER_COMMON=1 '-DDEP_EXT="m2p2"' -Isrc \
  tests/browser_common_test.cpp /tmp/ui_video_common.o -o /tmp/browser_common_test
/tmp/browser_common_test
```

CMake tests exercise configuration using SDK stubs, not hardware firmware
compilation. The host test exercises dispatch, Help selection and the video
adapter without linking a fallback driver. A full target build and UAT are
still required.
