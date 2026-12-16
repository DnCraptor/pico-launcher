# Classic Handhelds P2.1 — bounded directory and text surface

Scope: pico-launcher and the four Classic Handhelds emulators. No SDK changes.
This is an internal refactoring step, not the final resident service ABI.

## Directory memory

The browser allocates a visible page and a small path/scan workspace on entry,
releases them on return and does not allocate or access PSRAM. The current
standalone launcher's heap is in SRAM. Future embedded integration must supply
SRAM-only workspace/allocation; an emulator's PSRAM must not be used even
when the menu is open.

The old 2,500-entry static array is removed. Entries retain the full FatFS
filename, directories precede files, and the synthetic parent comes first.
Sorted selection of the smallest/largest bounded set keeps one page only;
scrolling the window reuses the overlapping entries and obtains missing
entries by one directory scan. Home/End scan directly from the appropriate
end. A scan failure or changed entry count invalidates the cached window.
Deletion rebuilds the page from SD, starting at the first entry. Empty
folders are safe. The path buffer is 256 bytes regardless of screen width;
paths beyond that limit are rejected, never truncated into another filename.

This trades directory-scan latency for bounded SRAM usage. The actual latency
on SD cards and the available SRAM for other application modes need hardware
measurement. The editor's document storage and the standalone fallback
framebuffer have not been refactored in this step.

## Text surface

The browser, help, viewer, editor and common UI widgets use `ui_video.h` through
an internal compatibility adapter. The active backend supplies its text grid
and a clipped text-output callback. The internal info structure also allows
pixel/cell sizes for later use. The default backend continues to use the
launcher's existing video driver and text buffer. No second driver is started
by this adapter. A bound driver is initialized and switched to text mode by
its owner before binding. Geometry is stable for a UI session; unbind/rebind
on mode changes. Invalid geometry or a failed callback query does not replace
the current backend. Supported geometry bounds are 16..160 columns and
8..100 rows (all current driver geometries fall in this range).

Help now wraps and scrolls on smaller surfaces, including 40-column TV-SOFT.
It still uses the resident text; application help and file association
callbacks will be part of the actual two-way service ABI.

## Remaining architecture work

The high/low linked service images, lifecycle, caller-provided SRAM state,
board-specific resource ownership, PSRAM initialization/block API, flash and
cartridge block API, and application-owned video/help/associations are not yet
wired into the four emulators. No changes to the P1/P2 flash layout or boot
handoff are made here. RP2040 resident support remains separate work.

## Host tests

```
c++ -std=c++17 -Wall -Wextra -Werror tests/directory_window_test.cpp -o /tmp/ch_dir
/tmp/ch_dir
cc -std=c11 -Wall -Wextra -Werror -Itests/ui_video_stub src/ui/ui_video.c tests/ui_video_test.c -o /tmp/ch_video
/tmp/ch_video
```
