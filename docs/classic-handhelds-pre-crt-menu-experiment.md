# P2.3c.3b: early ENTER_MENU handoff

Base: 047100cd6ea93eeb74a3d467d81172912aa55cdb.
Enable `-DCH_EXPERIMENTAL_PRE_CRT_MENU=ON` with the existing HIGH_VECTORS,
RESET_STUB and PRE_CRT options ON. Default PRE_CRT_MENU is OFF. Existing
standalone defaults stay unchanged. The extra UF2 suffix is `-PREMENU`.
The resident builder accepts `PRE_CRT_MENU` only with `PRE_CRT`; the
existing restriction on embedding experimental RESET_STUB remains.

The ordinary early path is unchanged. For an explicit ENTER_MENU, use the
same core0, watchdog timer reason and SDK 2.2.0 scratch4 gate as PRE_CRT.
Check the CHL2 signature, command, zero argument and check word. Require a
normal archive marker, ABI v1 signature/version/size and MENU capability,
then validate the original MSP/Thumb Reset and active low hook as in PRE_CRT.
On success clear the SRAM boot/UI words, publish MENU_READY using scratch
0..3 (signature last), restore the low VTOR and MSP, and branch directly to
application reset. No C calls, stack accesses or persistent SRAM allocation.
The new path does not call the ROM boot-type query; the established hardware
reason/scratch gate and active-vector checks are used, as in PRE_CRT.

If any check fails, no SRAM or scratch writes are performed and the old SDK
startup and constructor handle the request. FLASH continues to require the
resident's own CRT and drivers. Legacy relocated images and all other
commands retain the existing behavior. This is not yet the activation or
cross-image service API. The old constructor is intentionally retained.

UAT: USB-flash PREMENU and boot one previously working normal UF2. Check
return to the launcher. Testing the new branch specifically requires an
ABI-aware application issuing ENTER_MENU; a successful legacy application
boot alone does not demonstrate execution of the new branch. No target
emulator integration is included here. Disable PRE_CRT_MENU to return to
the tested PRECRT behavior.
