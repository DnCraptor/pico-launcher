# P2.3c.1 — isolated high IRQ vector experiment

Base: `1b9bf27511eec238cacc6245aa297be1e92c0e65`.
Default OFF: the SDK reset, vector initialization, boot header, linker script,
archive, UF2 writer and boot constructor keep the existing behavior.

Set `-DCH_EXPERIMENTAL_HIGH_VECTORS=ON` for a standalone launcher build.
The UF2 has suffix `-HIGHVEC`. Parent builds may explicitly pass
`HIGH_VECTORS` to `ch_launcher_add_resident`. Do not enable it for Common.

This experiment does not implement a high reset entry. The SDK's original
`.vectors` remains at the low address. Its normal RAM vector initialization
is skipped, and a replacement at the same SDK preinit priority copies IRQ
and exception slots from a read-only high-flash source in `.flashdata.*`.
The existing RAM vector allocation is reused, with SDK-style default IRQ
filling for minimal/short vector tables. The first two source words are
placeholders, not boot vectors; the RAM vector hook sets MSP metadata from
`__StackTop` and Reset from the current low sector. Thumb handlers use
assembler relocations. On normal archived application handoff the experimental
path explicitly restores low VTOR before jumping, while legacy handoff is
unchanged. No new reset stub, no change to the linker script, no installation
or boot-sector activation. SDK 2.2.0 ARM RP2350 only.

UAT: flash the HIGHVEC UF2 over USB, confirm browser video and keyboard, then
load a previously working application UF2 and return to the browser. If it
fails, set the option OFF and rebuild the original configuration. Do not
activate an embedded resident based on this experiment.
