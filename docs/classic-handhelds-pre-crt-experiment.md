# P2.3c.3a: early normal application handoff

Base: 1fe0faeff401cc080a7934802164659654561c6d, hardware-tested RESETSTUB.
Set `-DCH_EXPERIMENTAL_PRE_CRT=ON` with HIGH_VECTORS and RESET_STUB ON.
The standalone UF2 suffix is `-HIGHVEC-RESETSTUB-PRECRT`. Default PRE_CRT
is OFF; existing defaults for HIGH_VECTORS and RESET_STUB are unchanged.
Parent resident targets can pass PRE_CRT, but the existing experimental
RESET_STUB restriction on embedding still applies.

Only an ordinary core0 watchdog timeout with SDK scratch4 magic, empty
scratch0, legacy boot magic 3, no forced UI and normal archive marker 2
is eligible for the new early path. Verify archived Thumb reset range and
aligned SRAM stack, and require the active low reset word to point to this
stub and its low MSP to match the archive. On success consume the SRAM boot
magic, set low VTOR with barriers, restore the original MSP (unchanged
from the low boot table) and branch to the archived application reset.
No C calls, stack accesses, SDK runtime initialization, driver startup or
additional persistent SRAM. Only the application CRT runs on this path.

On all other paths (including scratch requests, legacy marker 5, invalid
archive, cold boot and forced UI), the original three-instruction SDK reset
trampoline and existing before_main() run unchanged. This experiment does
not add comprehensive image validation, change the old fallback checks or
activate a bundled resident. The existing constructor is retained for those
paths. Explicit FLASH and ENTER_MENU remain post-CRT in this iteration.

UAT: USB-flash the PRECRT UF2; check the launcher browser, boot a previously
working ordinary UF2 from SD, then reset and enter the launcher again. The
old image format at +64 KiB is not an early-path test. If it fails, disable
only PRE_CRT. Successful application startup alone does not prove that the
fast path was taken; a debugger trace at the stub can establish that later.
