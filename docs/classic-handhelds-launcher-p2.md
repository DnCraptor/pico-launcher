# Classic Handhelds launcher P2: handoff protocol

P2 extends P1, for the existing RP2350 ARM resident launcher only. No SDK
integration. No changes to the resident flash addresses or application ABI v1
wire layout. The resident descriptor occupies 24 bytes at 0x10FC0000; the
resident code is relinked within the same 256 KiB region. The menu capability is opt-in: do not advertise it until the
application implements `ch_launcher_take_menu_request()`.

## Menu ownership

When the launcher would normally open its browser, it checks the ABI descriptor
in the archived first application sector (normal or legacy). If its magic,
version, size and CAP_MENU are valid, the launcher requests a menu boot via
watchdog scratch. After reset, before_main transfers control using the existing
archived application reset vector and changes the request to MENU_READY.
The application consumes that marker after runtime initialization and opens its
own file manager/menu. The launcher never calls application-context pointers.
An ordinary boot is unchanged. Without CAP_MENU the stock browser is used.

## Application -> resident UF2 request

The client header `src/launcher_client.h` is the reference transport, not an
installer. The resident ABI descriptor at 0x10FC0000 carries two magic words,
protocol version, size and text bounds. `ch_launcher_resident_compatible()`
checks it and the active Reset vector. This is a compatibility check only;
the caller must first positively establish standalone/resident-owned execution.
A stale resident signature alone is not an execution-mode detector. Otherwise do not expose
the UF2 action. MOS, Kickstarter and older resident versions are not supported
by this client. With SD mounted and application file activity quiesced, pass
an absolute root-relative SD path (no volume specifier), at most 255 bytes,
ending in .uf2 (case insensitive). The client writes that byte string, without
NUL, to `/.ch-launcher-request`, closes it, sets the request in watchdog scratch
and resets. No app-context driver or function is called by the resident code.
The launcher consumes the command before processing the request, checks the
file and its hash, removes it, and invokes the existing P1 flasher. A failure
opens the stock browser; the request is not retried automatically.

## Wire format

Scratch 0..3 respectively contain 0x324C4843, command, argument and
`~(0x324C4843 ^ command ^ argument)`. Signature is written last. Only watchdog
timeout boots are eligible. Command 1 = FLASH (FNV-1a 32-bit hash of the path),
2 = ENTER_MENU (argument zero), 3 = MENU_READY (argument zero). Scratch 4..7
are not touched by this protocol. The existing SRAM boot/UI words remain for
old firmware; a FLASH request explicitly overrides them. The request file alone
is never sufficient to trigger programming. This is an integrity check, not
a cryptographic authorization mechanism. No automatic installation/update of
the resident block is implemented here.

Host test:

```
c++ -std=c++17 -Wall -Wextra -Werror tests/launcher_handoff_test.cpp -o /tmp/ch-handoff-test
/tmp/ch-handoff-test
```

Hardware: verify old UF2 switching and normal/forced launcher entry first.
Menu and file-manager handoff require a P2-aware application (next iteration).

## Explicit owner handoff (RP2040 and RP2350)

An app can opt in to owner-aware menu boot by reserving the ABI v1 page with
`ch_launcher_add_application_abi(app)` after SDK initialization. For an
existing non-default linker script, pass `LINKER_SCRIPT <path>`. It must
provide `ch_application_menu_entry` in its own CRT and call
`ch_launcher_take_owner(image_start)` at startup. Capability bit 4
(`CH_LAUNCHER_CAP_OWNER_HANDOFF`) authorizes Resident to emit command 4
(OWNER_READY) or 5 (OWNER_MENU_READY). Both carry the archived app reset
address as argument. The checksum and signature are the existing CHL2
format. Legacy guests without the bit retain the previous commands.

The normal-image early stubs on both chips publish the token only after
validating the archived application's vector and matching low boot hook;
RP2040 now handles a validated ENTER_MENU before running its resident CRT
as well. The token is consumed once after the app CRT, with a check of the
current low sector, full archive (except the replaced hook and trailing
marker), app ABI, high ABI and runtime manifest. A legacy relocated app,
a stale high signature, an unmatched archive or an external OS does not
grant owner permission. No high reads are done for a missing token. The
handoff is not cryptographic authentication.

`ch_launcher_prepare_flash(owner, image_start, path, &hash)` persists the
existing UF2 request only after positive owner validation. The caller must
close its own files first, unmount SD on successful preparation, set
CH_HANDOFF_FLASH with the returned hash, and perform its safe hardware reset.
If unmount fails, cancel without arming the request. The Resident consumes
the request and uses its previously tested UF2 writer. No live cross-image
call or application flash writer is added. This does not auto-install a
Resident onto a direct boot image; the compatible Resident is installed
separately first.
