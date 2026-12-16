# P2.3c.2: isolated reset trampoline

Base: 2bdbb5f980875d3ca10a49b414855eb92293983e (tested HIGHVEC).
Enable both `-DCH_EXPERIMENTAL_HIGH_VECTORS=ON` and
`-DCH_EXPERIMENTAL_RESET_STUB=ON`. Output suffix: `-HIGHVEC-RESETSTUB`.
RESET_STUB is OFF by default and requires HIGH_VECTORS. Embedding this
experimental resident into another firmware is rejected.

The low boot vector table uses assembler relocations, with the same IRQ
slots as the HIGHVEC source and resident MSP. Only the low reset entry points
to a new three-instruction Thumb trampoline. The original SDK `.vectors`
(input section including its default ISR code) is moved intact into high
`.text`, aligned to 512 bytes. The trampoline reads its second word and
branches to the original SDK reset handler. It never calls C, modifies MSP,
MSPLIM, VTOR, PRIMASK or the watchdog. The SDK boot metadata remains low and
explicit ENTRY_POINT/VECTOR_TABLE items are disabled for this experiment.
The tested HIGHVEC RAM initialization and existing `before_main()` remain.
The SDK reset handler must continue to initialize the CRT as before.

With RESET_STUB OFF the linker input placement, code, and names are the same
as before. This stage deliberately does not perform activation, change the
handoff policy, or establish a pre-CRT application-selection mechanism.

UAT: USB-flash the experimental UF2; check browser video/keyboard, then boot
one previously working UF2 and return to the browser. If it fails, disable
only RESET_STUB and rebuild the previously tested HIGHVEC configuration.
