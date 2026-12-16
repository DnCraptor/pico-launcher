# P2.2c: standalone fallback video boundary

The application owns video. The standalone launcher can start its original
hardware backend only when it owns core1, PIO, DMA and IRQ resources. This
iteration moves that startup into `fallback_video.cpp`; external text surfaces
continue to use `ui_video_bind`. It does not enable cross-image calls or
attempt to stop/reconfigure a live emulator video driver.

The fallback text framebuffer is allocated only when fallback starts: 2 bytes
per cell (2400 B at 40x30, 3180 B at 53x30, 4800 B at 80x30). Allocation failure
precedes hardware initialization; standalone goes to USB recovery. The buffer
lives until reset. No PSRAM access or allocation. Other driver allocations
and SDK state are unchanged.

The linker groups RAM input sections belonging to the selected fallback video
objects and the fallback startup module, inside the existing CRT ranges. The
48-byte read-only `.resident_video_layout` manifest at 0x10FC00B4 records the
four subranges: initialized data/code, BSS, scratch X, scratch Y. Each is an
exclusive-end interval. The existing boot/runtime/service descriptors remain
unchanged. `tools/resident_layout.py` reports these ranges and accepts older
ELFs too. The selectors match current CMake object basenames; no LTO-based
partitioning is claimed. Shared SDK code/state, heap allocations and alignment
outside these ranges are not accounted for as fallback-only.

The standalone CRT still copies/zeros all original ranges. These intervals
are NOT permission to reclaim SRAM or call a separately linked image. Next
work must arrange a genuinely shareable runtime (including SDK, allocator,
interrupts and hardware ownership), and verify the final map for each backend.
