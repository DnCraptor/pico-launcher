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

## Browser action and association registrations

Use `ch_browser_run_ex(&callbacks, &options)` for an emulator. The existing
`ch_browser_run(&callbacks)` is unchanged and requires no registrations.
The options are a borrowed, per-call registration table (not a cross-CRT ABI).
They are not saved in Resident or kept in global SRAM. For example, after
defining the application handlers:

```cpp
static ch_browser_location_t location{"\\GB", ""};
static const ch_browser_association_t files[] = {
    {"gb",  load_cartridge, "Run "},
    {"gbc", load_cartridge, "Run "},
    {"txt", import_palette, "Import "},
    {"csv", import_palette, "Import "},
    {"hex", import_palette, "Import "},
    {"gbbp", install_palette_pack, "Install "},
};
static const ch_browser_hotkey_t keys[] = {
    {0x13, 0, {"R", "Rec "}, is_rom_selected, record_rom},
    {0x19, 0, {"P", "Replay "}, is_rom_selected, replay_rom},
    {0x44, 0, {"F10", "Menu "}, nullptr, open_settings},
    {0x30, DPAD_B, {"B", "Demo "}, nullptr, start_demo},
    {0, DPAD_SELECT, {"SELECT", "Previous "}, nullptr, run_previous},
    {0, DPAD_START | DPAD_SELECT, {"START+SELECT", "Menu "},
     nullptr, open_settings},
};
const ch_browser_options_t options{
    files, sizeof(files) / sizeof(files[0]),
    keys, sizeof(keys) / sizeof(keys[0]), &location
};
const auto result = ch_browser_run_ex(&callbacks, &options);
```

* An association names one extension without a dot, case-insensitively. It
  has its own path handler and optional Enter/START label. Firmware (.uf2
  and the actual board suffix) always takes precedence; unregistered files
  still use legacy `can_open/open_file` or the viewer.
* A hotkey binds a normalized set-1 keyboard make code (E0-prefixed where
  appropriate), a gamepad mask from `nespad.h`, or both. Its optional pure
  predicate receives the current directory, selected name, full path (when
  representable) and directory flag. The callback can also run with no
  selected item. It runs only on a fresh make/press, not typematic repeat or
  a held gamepad key, and after the directory page and scan workspace are
  freed.
* Custom bindings consume the corresponding built-in input, even if disabled.
  Gamepad chords win over shorter bindings; their buttons cannot fall through
  when releasing part of the chord. Tab stays reserved for footer pagination.
  Duplicate key codes, gamepad masks or extensions are rejected; identical
  length overlapping chords are ordered by registration order.
* Hints derive from the same registration table, not a second list of
  presentation-only keys. Hints for disabled actions are hidden and
  recomputed when the selection changes. The Enter/START hint takes the
  selected registered association's label (or Open for directories, Flash
  for firmware). Overridden stock hints are removed or shortened. Tab cycles
  pages; pagination resets when the visible hint set changes. The existing
  `get_help` callback can provide the application's full F1 help; the
  stock Help describes the stock bindings.
* All handlers and predicates receive the same `callbacks.context`, or NULL.
  All registration arrays and strings must remain valid until return;
  selection strings/path are borrowed for the call. A true handler result
  exits with `CH_BROWSER_ACTION`, a false result refreshes the directory and
  restores the selected name if it remains present. The handler owns the
  application state changes (record/replay, palette import, settings, etc.).
* The optional location struct is caller-owned in/out state. The browser
  consumes the initial directory/focus and updates it before invoking a
  handler and on ordinary exit. Missing initial directories fall back to
  root; a missing filename selects the first entry. Restoring an item
  outside the visible page uses bounded memory with at most three extra
  directory scans, independent of its sorted rank.

Only transient allocation is used for the registration hints and request;
there is no per-application registry in Resident. This example is the
contract for the Game Boy integration, not a change to the emulator itself.

Host integration test (HID and MSC, no Pico SDK required):

```sh
sh tests/browser_registration_test.sh
```

Common accepts RP2040 (`m1p1`, `m2p1`, `PCp1`) and RP2350 ARM
(`m1p2`, `m2p2`, `z0p2`, `PCp2`, `PC3p2`). The P1 I/O maps match the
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
